# TAS観賞用カメラ — CollisionPartsの確保heapは固定フィールドではなくsead::HeapMgrのcurrent heapで決まる

調査日2026-11-02、対象LunaKit`feature/tas-observer-camera` 基準HEAD`3b78e83748ac7b4ac502619d8146ce0c9dfa650e`。SMO 1.0.0 `main-100` NSO/text SHA-256が[再現資料](TAS_OBSERVER_CAMERA_REPRODUCE.md)と一致することを確認し、動的シンボル＋ARM64で具体的なalloc経路を検査。[B] native実命令、[I]設計への推論。**今回C++ゲーム改造・Yuzu実行・地形borrowなし**。

## 1. Actor collision initializationの2つのcallsiteはどちらも同一の通常operator new [B]

[Actorの個別parts監査](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md)で確認した`CollisionParts`生成2本は：

~~~asm
8db588: mov w0,#0x170
8db58c: bl 0x72cbd8              ; _Znwm operator new(size_t)
8db59c: bl 0x847608              ; CollisionParts::CollisionParts
...
8db698: mov w0,#0x170
8db6b8: bl 0x72cbd8              ; same _Znwm
8db6c8: bl 0x847608
~~~

`0x72CBD8`の動的symtabは`_Znwm`。Heap指定付き別overload`_ZnwmPN4sead4HeapEi`は`0x72CEE8`であり、この2か所は**そちらを使っていない**。[B]

## 2. 通常operator newはHeapMgr::getCurrentHeapを参照する [B]

~~~asm
72cbe4: adrp x8,...
72cbe8: ldr x8,[x8,#0x7a8]       ; HeapMgr singletonへの参照
72cbf0: ldr x0,[x8]
72cbf4: cbz x0,0x72cc1c         ; 管理者不在ならfallback
72cbf8: bl 0x74608c            ; sead::HeapMgr::getCurrentHeap() const
72cbfc: cbz x0,0x72cc2c         ; current heapなしならnullptr return
72cc00: ldr x8,[x0]            ; Heap vptr
72cc04: ldr x3,[x8,#0x30]      ; virtual allocator
72cc08: orr w2,wzr,#8          ; alignment 8
72cc10: mov x1,x19             ; allocation size
72cc18: br x3                 ; そのheapでalloc
72cc1c..72cc28: b 0x724b94   ; 別fallback allocator
~~~

`0x74608C`はnative symtabの`sead::HeapMgr::getCurrentHeap() const`。関数内部`0x7460A8`でThread情報に基づく保存領域を読み、`0x7460B0`で得たThreadの`+0xB0`、該当ThreadなしではHeapMgr自身の`+0x08`を選んで`0x7460C0`でcurrent heap pointerを返す。

したがってこの2つの`CollisionParts`の確保heapは**関数呼出し時のcurrent heap**で決まる。Scene heapへの永続固定やActorの別参照countを、`LiveActor+0x80`の生ポインタだけから証明できない。[B/I]

## 3. G2bへの決定的な要求 [I]

Actor死亡によるsystem invalidation（`0x847B4C`）と、**実際のメモリ破棄／heap lifetime**は別概念。前者はStage生存中でも起き得ると証明済み。後者は実alloc時のcurrent heap選択、Scene heap tear-downとの紐付け、および対象Actorの破棄経路で検証する必要がある。

実Native地形ポインタをcloneや別threadへ長期借用する方式では、`Scene+0xB0`のlive確認や`Actor+0x80`のnon-null確認だけでは足りない。**G1bの先行Quiesce＋reader drain**に加え、parts取得時のheap/contextが生存し、actor validity/matrix/octree membershipが同一更新世代にあることを証明する必要がある。元Stage heap所有・再利用・current heapの切替は今回のこの関数単体から実時刻を確定していない。

できるなら安全なScene更新区間で**Native source pointersを所有されないまま公開せず、Observer側に値だけコピー**して、UI/render threadにはNative pointerを渡さない設計が依然第一候補。これはsnapshot取得時の競合/ゲーム非干渉を自動的には証明しない。

## 4. 版固定検証命令

- `0x8DB58C/0x8DB6B8`は両方`0x72CBD8`へBL（実main）。
- `0x72CBF8`は`0x74608C`へBL（動的シンボルで`sead::HeapMgr::getCurrentHeap`）。
- current Heapがある場合`0x72CC04`のvptr+0x30へ`0x72CC18`からBRする。
- `0x7460A8..0x7460C0`はcurrent heap保存領域の選択・読み出し。

以上は厳密に指定した1.0.0実命令の局所証明であり、Allocator全経路／current heapがどのStage heapか／実actor全パスを網羅したものではない。
