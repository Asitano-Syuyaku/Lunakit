#!/usr/bin/env python3
"""Check selected camera research against a locally supplied SMO 1.0.0 NSO.

This is an offline binary identity and instruction check, not a safety test.
It does not modify or export the game executable. Requires Python lz4.
"""

import argparse
import hashlib
import struct
import sys
from pathlib import Path

EXPECTED_NSO = "e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a"
EXPECTED_TEXT = "ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
EXPECTED_RODATA = "f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58"
EXPECTED_DATA = "761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586"

# Selected instruction words supporting the design boundaries. These are not
# comprehensive call-graph or side-effect checks.
CHECKS = {
    "arrow holder pool and triangle source-pointer retention": {
        0x8469E0: 0xF90016F6,  # Director+0x30 receives holder
        0x8469F8: 0xF9000AC0,  # holder initial free-list head
        0x846A0C: 0x91050108,  # pool cursor stride 0x140
        0x846A10: 0x9102812A,  # pool item +0xA0
        0x846A14: 0xF900012A,  # item pointer stored
        0x84722C: 0xF9401A68,  # Director's own Arrow holder
        0x847260: 0xF900090B,  # reused old hit/free list
        0x847268: 0xB900011F,  # reset Arrow result count
        0x848D48: 0xF9400A99,  # free-list head from holder
        0x848D50: 0xF9400328,  # pop next free item
        0x848D54: 0xF9000A88,  # update free-list head
        0x848D6C: 0x940021E7,  # initialize HitInfo
        0x848D80: 0xF9400689,  # holder pointer array
        0x848D88: 0xF8286939,  # store result item pointer
        0x848D94: 0xB9000288,  # increment holder count
        0x848E44: 0xA9400B83,  # KCHitInfo references
        0x848E48: 0xAA1903E0,  # HitInfo destination
        0x848E4C: 0xAA1503E1,  # CollisionParts source
        0x848E50: 0x94001E47,  # Triangle::fillData
        0x848E68: 0xD63F0100,  # optional virtual filter
        0x848E90: 0x97FB951F,  # filter reject removes holder item
        0x848F2C: 0x2D0E0F21,  # late hit position/distance
        0x848F3C: 0x39026328,  # late collision location
        0x848F44: 0x6B1B035F,  # ring loop after filter
        0x85078C: 0xAA0003F3,  # Triangle destination
        0x850790: 0xA9005674,  # store CollisionParts* / prism*
        0x850794: 0xF9000A63,  # store prism header pointer
    },
    "arrow scratch selection and callback reentrancy boundary": {
        0x8473A4: 0xF9401A61,  # Director's arrow result holder to keeper
        0x84B7BC: 0xAA0103F4,  # PtrArray keeper saves result holder
        0x84B7FC: 0xAA1403E1,  # forwards it to CollisionParts
        0x84B800: 0x97FFF4E6,  # PtrArray keeper -> checkStrikeArrow
        0x849DA4: 0xAA1503E1,  # Octree keeper forwards result holder
        0x849DA8: 0x97FFFB7C,  # Octree keeper -> checkStrikeArrow
        0x848BF4: 0xAA0103F4,  # CollisionParts saves result holder in x20
        0x848CA0: 0xB000AC96,  # x22 = shared ring page
        0x848CA4: 0x911262D6,  # x22 = shared ring header
        0x848CA8: 0xAA1603E3,  # x3 = ring header for lower-level query
        0x848D10: 0xF800C2DF,  # reset ring start/count
        0x848D20: 0x94002A17,  # lower-level KCollisionServer checkArrow
        0x848DA0: 0xB94012C8,  # use ring again after lower-level return
        0x848DAC: 0x294126C8,  # read ring capacity/start
        0x848DC0: 0xF94002C9,  # read ring buffer pointer
        0x848E44: 0xA9400B83,  # read current hit to form result
        0x848E68: 0xD63F0100,  # invoke optional virtual filter in hit loop
        0x848F44: 0x6B1B035F,  # continue iterating ring after callback
    },
    "native main camera updater and pose layout": {
        0x830F04: 0xB9000A74,  # CameraDirector count at +0x08
        0x830F70: 0xF9001260,  # updater array at +0x20
        0x831BBC: 0xF9401268,  # native update reads updater array
        0x831BD0: 0x9400175F,  # calls CameraPoseUpdater::update
        0x8376D8: 0x3900E269,  # updater main-view flag at +0x38
        0x837718: 0xF8040EA8,  # LookAtCamera object at updater +0x40
        0x837740: 0xB9003ABF,  # default position x at LookAtCamera +0x38
        0x837720: 0xF803C2A8,  # default position y/z at +0x3c
        0x83772C: 0xF80542A8,  # default up y at +0x54
    },
    "shared scene info before native init": {
        0x8318DC: 0xF9401B08,  # ldr x8, [x24, #0x30]
        0x8318E4: 0xF9005268,  # str x8, [x19, #0xa0]
        0x831914: 0xD63F0100,  # blr x8
    },
    "clipping checks registered view validity": {
        0x842C04: 0x39401009,  # ldrb w9, [x0, #4]
        0x842C08: 0x340001C9,  # cbz w9, ...
    },
    "collision state and shared scratch are mutable": {
        0x8473AC: 0xD63F0100,  # blr x8
        0x8473B0: 0xA9027E7F,  # stp xzr, xzr, [x19, #0x20]
        0x848D10: 0xF800C2DF,  # stur xzr, [x22, #0xc]
        0x848D24: 0xB94012DA,  # ldr w26, [x22, #0x10]
        0x853A24: 0xB900118B,  # str w11, [x12, #0x10]
        0x853A34: 0xF9000909,  # str x9, [x8, #0x10]
    },
    "collision constructor registers through an executor": {
        0x846990: 0x52A00034,  # mov w20, #0x10000
        0x846998: 0x72880014,  # movk w20, #0x4000
        0x8469D4: 0x91400695,  # add x21, x20, #1, lsl #12
        0x8469EC: 0x97FB99CE,  # first large buffer allocation
        0x846A6C: 0x97FB99AE,  # second large buffer allocation
        0x846AEC: 0x97FB998E,  # third large buffer allocation
        0x847074: 0xF94007E1,  # ldr x1, [sp, #8] (executor)
        0x847084: 0x94013260,  # bl registerExecutorUser
        0x893A10: 0x17FFF722,  # b ExecuteDirector::registerUser
        0x8916AC: 0xB9400EA8,  # ldr w8, [x21, #0xc]
        0x8916E8: 0xB9401AA8,  # ldr w8, [x21, #0x18]
    },
    "other collision shapes also use the shared scratch": {
        0x848910: 0xB000AC9B,  # sphere: shared page
        0x84891C: 0x9112637B,  # sphere: shared ring address
        0x84892C: 0xF800C37F,  # sphere: reset ring
        0x848944: 0xAA1B03E3,  # sphere: pass ring
        0x8492A4: 0x9000AC9B,  # player sphere: shared page
        0x8492B0: 0x9112637B,  # player sphere: shared ring address
        0x8492C0: 0xF800C37F,  # player sphere: reset ring
        0x8492D8: 0xAA1B03E3,  # player sphere: pass ring
        0x849694: 0x9000AC94,  # disk: shared page
        0x8496A0: 0x91126294,  # disk: shared ring address
        0x8496B0: 0xF800C29F,  # disk: reset ring
        0x8496D0: 0xAA1403E4,  # disk: pass ring
    },
    "skip flag permits nerve native arrow query": {
        0x97222C: 0x79091A7F,  # constructor zeroes +0x48c and +0x48d
        0x972448: 0x39523008,  # separate +0x48c controls nerve
        0x972B40: 0x39523668,  # skip +0x48d
        0x972B4C: 0x14000093,  # branch to nerve
        0x972D9C: 0x97FF9A0E,  # updateNerve
        0x972DA4: 0x350000E8,  # skip restore when +0x48d
        0x959698: 0xF9400108,  # active nerve vptr
        0x95969C: 0xAA1303E1,  # nerve keeper argument
        0x9739E4: 0x39523267,  # nerve A reads +0x48c
        0x973A00: 0x97FFFD60,  # nerve A calls Arrow logic
        0x973A60: 0xF9400020,  # nerve B forwards owner
        0x973870: 0x39523267,  # nerve B reads +0x48c
        0x973884: 0x97FFFDBF,  # nerve B calls Arrow logic
        0x972FC0: 0x91004048,  # IUseCollision subobject
        0x973130: 0x97FB632C,  # active keeper lookup
        0x973140: 0xF9401D08,  # keeper virtual +0x38
        0x97314C: 0xD63F0100,  # BLR query
        0x84BDE0: 0xA9BF7BFD,  # getter helper
        0x84BDF4: 0xF9400400,  # director+0x08 active keeper
        0x849DA8: 0x97FFFB7C,  # Octree to CollisionParts Arrow
        0x84B800: 0x97FFF4E6,  # PtrArray to CollisionParts Arrow
        0x9739CC: 0xF81E0FF3,  # nerve A entry
        0x973844: 0xD100C3FF,  # nerve B entry
        0x972F20: 0x94000018,  # Arrow helper caller
        0x84B188: 0x9100A003,  # Octree checkStrikeArrow
        0x973A04: 0x36000140,  # nerve A result branch
    },
    "E3 delete uses separate async worker and pre-start gate": {
        0x50B2D0: 0xF946E529,  # GOT first async worker callback
        0x50B31C: 0x941481DD,  # first AsyncFunctorThread constructor
        0x50B324: 0xF900E675,  # first worker stored at E3+0x1c8
        0x50B344: 0xB000CA48,  # GOT page for E3 delete method
        0x50B348: 0xF946ED08,  # loads GOT +0xdd8
        0x50B35C: 0xA903FFE8,  # functor saves E3 delete method
        0x50B360: 0x941481CC,  # delete AsyncFunctorThread constructor
        0x50B364: 0xF900EA75,  # delete worker at E3+0x1d0
        0x50C970: 0xF940E660,  # separate first worker
        0x50C974: 0x94147CB6,  # first worker start
        0x50C97C: 0x94147CC2,  # first worker isFinished
        0x50D348: 0x94113260,  # E3 pre-start first-step test
        0x50D350: 0x390CAA7F,  # E3 started byte reset
        0x50D358: 0xF9003E7F,  # base Sequence scene +0x78 cleared
        0x50D35C: 0x14000021,  # return path before worker start
        0x50D3B0: 0xF940EA60,  # deletion worker E3+0x1d0
        0x50D3B4: 0x94147A26,  # deletion worker start
        0x50D3BC: 0x390CAA68,  # started marker +0x32a
        0x50D3CC: 0xF940EA60,  # deletion worker E3+0x1d0
        0x50D3D0: 0x94147A2D,  # deletion worker isFinished
        0x50BB0C: 0xF9405A60,  # E3 owned Scene +0xb0
        0x50BB1C: 0xD63F0100,  # Scene deleting destructor BLR
        0x50BB24: 0xF9005A7F,  # E3+0xb0 cleared only after dtor
        0x50BB60: 0x1410ADC2,  # destroySceneHeap tail call
        0xA2BBCC: 0xD63F0100,  # AsyncFunctorThread invokes functor
        0xA2BBD4: 0x39006268,  # worker completion byte
        0xA2BC84: 0x39406000,  # isFinished reads its own byte
    },
    "Hakoniwa Nerve delete hooks bypass standalone methods": {
        0x9595D4: 0xF9400400,  # NerveExecutor -> NerveKeeper
        0x9595DC: 0x14000019,  # route to NerveKeeper update
        0x959694: 0xF9400008,  # current Nerve vptr
        0x959698: 0xF9400108,  # vtable first slot
        0x95969C: 0xAA1303E1,  # x1 = NerveKeeper*
        0x9596A0: 0xD63F0100,  # call Nerve::execute virtually
        0x511ABC: 0xF9400020,  # Prepare Nerve starts: state=*[x1]
        0x511AC0: 0xF9400C08,  # state->Sequence
        0x511AC4: 0xF9003D1F,  # directly clear base Scene
        0x511AEC: 0xF81E0FF3,  # Delete Nerve independent entry
        0x511AF8: 0xF9400033,  # Delete Nerve state=*[x1]
        0x511B0C: 0x94146850,  # Delete Nerve directly starts worker
        0x511B14: 0x9414685C,  # Delete Nerve directly checks worker
        0x511B4C: 0xF9400020,  # third Nerve independent dispatch entry
    },
    "G1b Nerve owner, pending scene and E3 direct call": {
        0x511814: 0x94111FE2,  # delete state constructor builds NerveExecutor
        0x51184C: 0x94111F4F,  # state creates NerveKeeper
        0x9595AC: 0xAA1503E1,  # owner state as NerveKeeper constructor arg
        0x959600: 0xA9007E81,  # NerveKeeper+0 = owner state
        0x95969C: 0xAA1303E1,  # Nerve::execute x1 = keeper
        0x9596A0: 0xD63F0100,  # actual vtable dispatch
        0x9596A4: 0xB9401A68,  # after Nerve execute
        0x9596D4: 0xF9000288,  # commit pending Nerve
        0x5119B4: 0xF9001001,  # state+0x20 is Scene value
        0x5118D4: 0xF9401260,  # deleting worker reads state+0x20
        0x511AC4: 0xF9003D1F,  # prepare Nerve clears Sequence+0x78
        0x511AF8: 0xF9400033,  # delete Nerve state from keeper
        0x511B0C: 0x94146850,  # delete Nerve starts worker
        0x50E984: 0x321D07E0,  # 24B NerveExecutor allocation
        0x50E994: 0x97F37F60,  # +0x408 object constructor (not delete state)
        0x50E998: 0xF9020675,  # Sequence+0x408 stored
        0x50EB98: 0x321A03E0,  # 64B delete state allocation
        0x50EBAC: 0x94000B10,  # HakoniwaStateDeleteScene constructor
        0x50EBB4: 0xF9007A77,  # Sequence+0xF0 stored
        0x50F040: 0xF9420660,  # separate +0x408 NerveExecutor
        0x50F044: 0x94112964,  # first Hakoniwa Nerve update
        0x50F048: 0xAA1303E0,  # same sequence
        0x50F04C: 0x94138C05,  # then base Sequence::update
        0x9F2070: 0xF9404260,  # pending Scene+0x80 takes priority
        0x9F2074: 0xB4000060,  # absent pending skips promote
        0x9F2078: 0xA907FE60,  # promote pending into +0x78 and clear +0x80
        0x9F2080: 0xF9403E60,  # otherwise use +0x78
        0x9F2084: 0xB40000C0,  # absent Scene skips movement
        0x9F2098: 0xD63F0100,  # optional Scene movement
        0x9F20AC: 0x97FD9D4A,  # base Sequence Nerve update later
        0x50D1E8: 0xAA1303E0,  # E3 caller x0 = E3Sequence
        0x50D1EC: 0x94000051,  # direct BL E3 delete state 0x50D330
        0x50D330: 0xA9BE4FF4,  # E3 delete state function entry
        0x50D358: 0xF9003E7F,  # E3 base +0x78 cleared
        0x50D3B4: 0x94147A26,  # E3 delete worker start
    },
    "Hakoniwa Sequence state dispatch and wait Nerve": {
        0x50EB98: 0x321A03E0,  # allocate 64-byte delete state
        0x50EBAC: 0x94000B10,  # state constructor
        0x50EBB4: 0xF9007A77,  # sequence+0xf0
        0x50ED2C: 0xF9407A61,  # delete state registration #1
        0x50ED34: 0x9100E322,  # Sequence Nerve key +0x38
        0x50ED40: 0x94113102,  # register mapping via state
        0x50ED44: 0xF9407A61,  # delete state registration #2
        0x50ED4C: 0x91010322,  # key +0x40
        0x50ED58: 0x94113114,  # second mapping
        0x95B148: 0xA9BD57F6,  # Nerve registration wrapper
        0x95B174: 0xD63F0100,  # state init callback
        0x95B188: 0xF9401000,  # use keeper's holder at +0x20
        0x95B1A4: 0x17FFF9E7,  # registration tail
        0x959940: 0xB9800408,  # mapping count
        0x959950: 0xA9000901,  # selected state & Nerve key
        0x510D7C: 0xF9400020,  # Sequence Nerve execute first mapping
        0x510D80: 0x17FFFD0F,  # tail to 0x5101BC
        0x510D84: 0xF9400020,  # Sequence Nerve execute second mapping
        0x510D88: 0x17FFFD0D,  # tail to 0x5101BC
        0x5101BC: 0xF81C0FF7,  # shared Sequence Nerve body
        0x510330: 0x94112BB0,  # selected state update wrapper
        0x95B1F0: 0xA9BF7BFD,  # selected state update helper
        0x95B204: 0xF9401000,  # holder from seq virtual getter
        0x95B20C: 0x17FFF9D7,  # tail to state dispatch 0x959968
        0x959968: 0xF9400808,  # selected entry
        0x959970: 0xF9400100,  # state object
        0x959978: 0xF9401901,  # state virtual+0x30
        0x95997C: 0xD61F0020,  # state virtual dispatch
        0x9597D4: 0xF81E0FF3,  # selected state's virtual method
        0x9597E4: 0x97FFFF7C,  # state NerveExecutor::updateNerve
        0x511AC8: 0x3940C408,  # state+0x31 optional waiting branch
        0x511ACC: 0x340000A8,  # zero -> Delete
        0x511AD8: 0x91002101,  # nonzero -> intermediate Nerve
        0x511B4C: 0xF9400020,  # intermediate Nerve entry
        0x511B50: 0x17FFFFA8,  # tail to 0x5119F0
        0x511A2C: 0x36000140,  # readiness dependent wait
        0x511A50: 0x14112029,  # changeNerve to Delete
    },
    "Hakoniwa wait Nerve flag and native ready condition": {
        0x5102FC: 0x710002DF,  # check state flag
        0x510300: 0x1A9F07E2,  # w2 is state flag
        0x510304: 0x320003E3,  # w3 always 1
        0x510308: 0xAA1403E0,  # state pointer
        0x51030C: 0xAA1503E1,  # Scene pointer
        0x510310: 0x940005A6,  # call state setter
        0x5119A8: 0x12000048,  # mask state flag
        0x5119AC: 0x3900C008,  # state+0x30
        0x5119B0: 0x12000068,  # mask w3
        0x5119B4: 0xF9001001,  # state+0x20 Scene
        0x5119B8: 0xB9003404,  # state+0x34
        0x5119BC: 0x3900C408,  # state+0x31=w3
        0x511AC8: 0x3940C408,  # Prepare reads +0x31
        0x511ACC: 0x340000A8,  # 0 branches directly Delete
        0x511AD8: 0x91002101,  # 1 selects Wait key
        0x511B4C: 0xF9400020,  # Wait Nerve x1 owner
        0x511B50: 0x17FFFFA8,  # Wait tail to 0x5119F0
        0x511A00: 0xF9401268,  # state Scene
        0x511A04: 0xF9406114,  # Scene+0xc0
        0x511A10: 0xB4000174,  # null inner first step direct
        0x511A18: 0x940BE9C6,  # Wait init
        0x511A20: 0x940BE9D6,  # Wait game update
        0x511A28: 0x940BE9E5,  # readiness check
        0x511A2C: 0x36000140,  # false returns
        0x511A38: 0x9412FD49,  # ready cleanup
        0x80C1BC: 0xF9403408,  # inner+0x68
        0x80C1C4: 0x39410108,  # inner child+0x40
        0x80C1D4: 0x320003E0,  # null child ready
        0x5116F4: 0x2A1F03E3,  # other direct call passes w3=0
        0x5120B0: 0x2A1F03E3,  # other direct call passes w3=0
        0x512360: 0x2A1F03E3,  # other direct call passes w3=0
        0x5123E0: 0x2A1F03E3,  # other direct call passes w3=0
        0x512A28: 0x2A1F03E3,  # other direct call passes w3=0
        0x512E9C: 0x2A1F03E3,  # other direct call passes w3=0
        0x513774: 0x2A1F03E3,  # other direct call passes w3=0
        0x513D5C: 0x2A1F03E3,  # other direct call passes w3=0
        0x513DCC: 0x2A1F03E3,  # other direct call passes w3=0
    },
    "Hakoniwa intermediate native parameter propagation": {
        0x5102EC: 0x94006C44,  # value-only trace of w1=0/75/native fan-out
        0x5102F0: 0x7200001F,  # value-only trace of w1=0/75/native fan-out
        0x5102F4: 0x52800968,  # value-only trace of w1=0/75/native fan-out
        0x5102F8: 0x1A8813E4,  # value-only trace of w1=0/75/native fan-out
        0x52B3FC: 0xF9401008,  # value-only trace of w1=0/75/native fan-out
        0x52B400: 0x3967F900,  # value-only trace of w1=0/75/native fan-out
        0x511A34: 0xB9403661,  # value-only trace of w1=0/75/native fan-out
        0x9D0F5C: 0xB4000080,  # value-only trace of w1=0/75/native fan-out
        0x9D0F60: 0xF9406000,  # value-only trace of w1=0/75/native fan-out
        0x9D0F68: 0x140044BE,  # value-only trace of w1=0/75/native fan-out
        0x9E2260: 0xF9400808,  # value-only trace of w1=0/75/native fan-out
        0x9E2264: 0xB40000C8,  # value-only trace of w1=0/75/native fan-out
        0x9E2268: 0xF9400100,  # value-only trace of w1=0/75/native fan-out
        0x9E2278: 0x14002DE8,  # value-only trace of w1=0/75/native fan-out
        0x9EDA44: 0x2A0103F6,  # value-only trace of w1=0/75/native fan-out
        0x9EDA80: 0x2A1603E1,  # value-only trace of w1=0/75/native fan-out
        0x9EDA8C: 0x94025777,  # value-only trace of w1=0/75/native fan-out
        0x9EDAB0: 0x2A1603E1,  # value-only trace of w1=0/75/native fan-out
        0x9EDABC: 0x9402576B,  # value-only trace of w1=0/75/native fan-out
        0xA83884: 0x2A0103F4,  # value-only trace of w1=0/75/native fan-out
        0xA83900: 0x2A1403E1,  # value-only trace of w1=0/75/native fan-out
        0xA83908: 0x94004A15,  # value-only trace of w1=0/75/native fan-out
        0xA96174: 0x2A0103F3,  # value-only trace of w1=0/75/native fan-out
        0xA961B8: 0x2A1303E1,  # value-only trace of w1=0/75/native fan-out
        0xA961BC: 0x940005F4,  # value-only trace of w1=0/75/native fan-out
    },
    "E3 helper workers started-after-delete and Nerve dispatch aliases": {
        0x50A340: 0xD101C3FF,  # E3 helper/worker/ready path
        0x50A3E0: 0x941485AC,  # E3 helper/worker/ready path
        0x50A3E8: 0xF9000674,  # E3 helper/worker/ready path
        0x50A424: 0x9414859B,  # E3 helper/worker/ready path
        0x50A42C: 0xF9000A74,  # E3 helper/worker/ready path
        0x50A9D0: 0xF81E0FF3,  # E3 helper/worker/ready path
        0x50A9E0: 0xF9400A60,  # E3 helper/worker/ready path
        0x50A9E4: 0x941484A8,  # E3 helper/worker/ready path
        0x50A9E8: 0x360000A0,  # E3 helper/worker/ready path
        0x50A9EC: 0xF9400660,  # E3 helper/worker/ready path
        0x50A9F8: 0x141484A3,  # E3 helper/worker/ready path
        0x50B2A4: 0x321A03E0,  # E3 helper/worker/ready path
        0x50B2B0: 0x97FFFC24,  # E3 helper/worker/ready path
        0x50B2B8: 0xF900F275,  # E3 helper/worker/ready path
        0x50D13C: 0xF81D0FF5,  # E3 helper/worker/ready path
        0x50D16C: 0xF9405A60,  # E3 helper/worker/ready path
        0x50D174: 0x94130F7A,  # E3 helper/worker/ready path
        0x50D180: 0xF9406114,  # E3 helper/worker/ready path
        0x50D188: 0xAA1403E0,  # E3 helper/worker/ready path
        0x50D18C: 0x940BFBE9,  # E3 helper/worker/ready path
        0x50D1EC: 0x94000051,  # E3 helper/worker/ready path
        0x50D330: 0xA9BE4FF4,  # E3 helper/worker/ready path
        0x50D340: 0x9402C9A6,  # E3 helper/worker/ready path
        0x50D350: 0x390CAA7F,  # E3 helper/worker/ready path
        0x50D358: 0xF9003E7F,  # E3 helper/worker/ready path
        0x50D368: 0xF9405A68,  # E3 helper/worker/ready path
        0x50D370: 0xF9406114,  # E3 helper/worker/ready path
        0x50D37C: 0x940BFB7F,  # E3 helper/worker/ready path
        0x50D384: 0x940BFB8E,  # E3 helper/worker/ready path
        0x50D38C: 0x320003E8,  # E3 helper/worker/ready path
        0x50D390: 0x390D0268,  # E3 helper/worker/ready path
        0x50D394: 0x14000005,  # E3 helper/worker/ready path
        0x50D398: 0x2A1F03E8,  # E3 helper/worker/ready path
        0x50D3A0: 0x394D0268,  # E3 helper/worker/ready path
        0x50D3A8: 0x394CAA68,  # E3 helper/worker/ready path
        0x50D3B4: 0x94147A26,  # E3 helper/worker/ready path
        0x50D3BC: 0x390CAA68,  # E3 helper/worker/ready path
        0x50D3C0: 0xF940F260,  # E3 helper/worker/ready path
        0x50D3C4: 0x97FFF583,  # E3 helper/worker/ready path
        0x50D3C8: 0x360000A0,  # E3 helper/worker/ready path
        0x50D3CC: 0xF940EA60,  # E3 helper/worker/ready path
        0x50D3D0: 0x94147A2D,  # E3 helper/worker/ready path
        0x50D3D4: 0x52000008,  # E3 helper/worker/ready path
        0x50D3D8: 0x14000002,  # E3 helper/worker/ready path
        0x50D3DC: 0x320003E8,  # E3 helper/worker/ready path
        0x50D3E4: 0x12000100,  # E3 helper/worker/ready path
        0x50DE74: 0xF9400020,  # E3 helper/worker/ready path
        0x50DE78: 0x17FFFCB1,  # E3 helper/worker/ready path
        0x50DE7C: 0xF9400020,  # E3 helper/worker/ready path
        0x50DE80: 0x17FFFCAF,  # E3 helper/worker/ready path
        0x50DE84: 0xF9400020,  # E3 helper/worker/ready path
        0x50DE88: 0x17FFFCAD,  # E3 helper/worker/ready path
        0x50DE8C: 0xF9400020,  # E3 helper/worker/ready path
        0x50DE90: 0x17FFFCAB,  # E3 helper/worker/ready path
        0x50DE94: 0xF9400020,  # E3 helper/worker/ready path
        0x50DE98: 0x17FFFCA9,  # E3 helper/worker/ready path
    },
    "E3 Destroy RTTI and resource worker actual callbacks": {
        0x50A454: 0xD10103FF,  # home-stage resource helper callback
        0x50A618: 0xD102C3FF,  # WorldList resource helper callback
        0x50A4F8: 0xF9401108,  # helper A releases old resource
        0x50A500: 0xF9001A7F,  # helper+0x30 cleared
        0x50A73C: 0x3940E268,  # helper B tests stop request
        0x50A754: 0x3900E668,  # helper B completed marker
        0x50A8C4: 0x3900E008,  # helper stop request
        0x50A93C: 0x941484C4,  # helper worker A re-start
        0x50A9B4: 0x941484A6,  # helper worker B re-start
        0x50D13C: 0xF81D0FF5,  # destroy-only common entry
        0x50D174: 0x94130F7A,  # game processing prior to older hook
        0x50D18C: 0x940BFBE9,  # game processing prior to older hook
        0x5BF9D8: 0x2A1F03E0,  # no-op returns zero
        0x5BF9DC: 0xD65F03C0,  # no-op ret
    },
    "both Sequence destructors bypass delete Nerves": {
        0x50AF7C: 0xD100C3FF,  # E3 normal destructor entry
        0x50AFA8: 0xF9405A68,  # E3+0xb0 Scene
        0x50AFB4: 0xF9406114,  # Scene+0xc0
        0x50AFC0: 0x940C047F,  # ready
        0x50AFCC: 0x940C0459,  # native Scene helper init
        0x50AFD8: 0x940C0468,  # native Scene helper update
        0x50AFE0: 0x940C0477,  # ready recheck
        0x50AFE4: 0x3607FF80,  # native wait loop
        0x50AFE8: 0xF9405A60,  # E3+0xb0 Scene
        0x50AFF0: 0xF9400008,  # Scene vptr
        0x50AFF4: 0xF9400908,  # Scene deleting destructor slot
        0x50AFF8: 0xD63F0100,  # direct Stage delete BLR
        0x50AFFC: 0xF9005A7F,  # E3+0xb0 null after dtor
        0x50B0C0: 0xF81E0FF3,  # E3 deleting destructor entry
        0x50B0D0: 0x97FFFFAB,  # invokes normal E3 destructor
        0x50E428: 0xD100C3FF,  # Hakoniwa normal destructor entry
        0x50E454: 0xF9405A68,  # Hakoniwa+0xb0 Scene
        0x50E45C: 0xB40002C8,  # Scene null short circuit
        0x50E460: 0xF9406114,  # Scene+0xc0
        0x50E46C: 0x940BF754,  # ready
        0x50E478: 0x940BF72E,  # native Scene helper init
        0x50E484: 0x940BF73D,  # native Scene helper update
        0x50E488: 0xF9410260,  # Sequence+0x200
        0x50E494: 0x940BF74A,  # ready recheck
        0x50E49C: 0xF9405A60,  # Hakoniwa+0xb0 Scene
        0x50E4A4: 0xF9400008,  # Scene vptr
        0x50E4A8: 0xF9400908,  # deleting destructor slot
        0x50E4AC: 0xD63F0100,  # direct Stage delete BLR
        0x50E4B0: 0xF9005A7F,  # Hakoniwa+0xb0 null after dtor
        0x50E5B8: 0xF81E0FF3,  # Hakoniwa deleting dtor entry
        0x50E5C8: 0x97FFFF98,  # calls normal Hakoniwa dtor
        0x50DEA4: 0xF9400020,  # E3 DestroyToRebootEnd Nerve wrapper
        0x50DEA8: 0x17FFFD52,  # tail to 0x50D3F0, not early Destroy entry
        0x50D3F0: 0xF81E0FF3,  # separate post-destroy state entry
        0x50D400: 0xF940DE60,  # E3+0x1b8, not +0xb0
        0x50D4E4: 0xF84207F3,
        0x50D4E8: 0xD65F03C0,
    },
    "Actor-owned parts construction and death invalidate": {
        0x8DB588: 0x52802E00,  # resource path alloc size 0x170
        0x8DB58C: 0x97F94593,  # new collision parts allocation
        0x8DB59C: 0x97FDB01B,  # CollisionParts constructor
        0x8DB5F8: 0x97FDB155,  # initial system invalidation
        0x8DB5FC: 0xF9004276,  # Actor+0x80 parts
        0x8DB698: 0x52802E00,  # file path alloc size 0x170
        0x8DB6B8: 0x97F94548,  # file path allocate
        0x8DB6C8: 0x97FDAFD0,  # file path constructor
        0x8DB724: 0x97FDB10A,  # file path initial invalidation
        0x8DB728: 0xF900435B,  # Actor+0x80 parts
        0x90D5A8: 0xF9404268,  # makeActorAlive parts
        0x90D5AC: 0xB4000068,  # null guard
        0x90D5B4: 0x97FF2A27,  # validateCollisionPartsBySystem
        0x8D7E64: 0xF9404293,  # helper loads Actor+0x80
        0x8D7E6C: 0x97FDBF11,  # parts validateBySystem
        0x90D70C: 0xF9404268,  # makeActorDead parts
        0x90D710: 0xB4000068,  # null guard
        0x90D718: 0x97FF29E7,  # invalidateCollisionPartsBySystem
        0x8D7EB4: 0xF9404000,  # wrapper loads Actor+0x80
        0x8D7EB8: 0x17FDBF25,  # tail parts invalidateBySystem
        0x847B5C: 0x3945A668,  # read system validity
        0x847B68: 0x3905A67F,  # clear system validity
        0x847B6C: 0x3905AA7F,  # clear dependent flag
        0x847B94: 0xF9400E68,  # read Octree membership
        0x847BC8: 0xD61F0040,  # tail virtual membership handler
    },
    "audio finalization is not CollisionParts lifetime": {
        0x9CE544: 0xF9406260,  # native AudioDirector / stopAllSe evidence
        0x9CE568: 0x97F8F71D,  # native AudioDirector / stopAllSe evidence
        0x80C140: 0xF9403660,  # native AudioDirector / stopAllSe evidence
        0x80C14C: 0x940004DE,  # native AudioDirector / stopAllSe evidence
        0x80C188: 0xF9403660,  # native AudioDirector / stopAllSe evidence
        0x80C190: 0x940004E2,  # native AudioDirector / stopAllSe evidence
        0x80C1BC: 0xF9403408,  # native AudioDirector / stopAllSe evidence
        0x80C1C4: 0x39410108,  # native AudioDirector / stopAllSe evidence
        0x80C1D4: 0x320003E0,  # native AudioDirector / stopAllSe evidence
        0x511A00: 0xF9401268,  # native AudioDirector / stopAllSe evidence
        0x511A04: 0xF9406114,  # native AudioDirector / stopAllSe evidence
        0x511A18: 0x940BE9C6,  # native AudioDirector / stopAllSe evidence
        0x511A20: 0x940BE9D6,  # native AudioDirector / stopAllSe evidence
        0x511A28: 0x940BE9E5,  # native AudioDirector / stopAllSe evidence
        0x511A34: 0xB9403661,  # native AudioDirector / stopAllSe evidence
        0x511A38: 0x9412FD49,  # native AudioDirector / stopAllSe evidence
        0x9D0F60: 0xF9406000,  # native AudioDirector / stopAllSe evidence
        0x9D0F68: 0x140044BE,  # native AudioDirector / stopAllSe evidence
        0x9E2260: 0xF9400808,  # native AudioDirector / stopAllSe evidence
        0x9E2278: 0x14002DE8,  # native AudioDirector / stopAllSe evidence
        0x50D16C: 0xF9405A60,  # native AudioDirector / stopAllSe evidence
        0x50D174: 0x94130F7A,  # native AudioDirector / stopAllSe evidence
        0x50D18C: 0x940BFBE9,  # native AudioDirector / stopAllSe evidence
        0x50D37C: 0x940BFB7F,  # native AudioDirector / stopAllSe evidence
        0x50D384: 0x940BFB8E,  # native AudioDirector / stopAllSe evidence
        0x50AFB4: 0xF9406114,  # native AudioDirector / stopAllSe evidence
        0x50AFC0: 0x940C047F,  # native AudioDirector / stopAllSe evidence
        0x50AFCC: 0x940C0459,  # native AudioDirector / stopAllSe evidence
        0x50AFD8: 0x940C0468,  # native AudioDirector / stopAllSe evidence
        0x50AFE0: 0x940C0477,  # native AudioDirector / stopAllSe evidence
        0x50E460: 0xF9406114,  # native AudioDirector / stopAllSe evidence
        0x50E46C: 0x940BF754,  # native AudioDirector / stopAllSe evidence
        0x50E478: 0x940BF72E,  # native AudioDirector / stopAllSe evidence
        0x50E484: 0x940BF73D,  # native AudioDirector / stopAllSe evidence
        0x50E494: 0x940BF74A,  # native AudioDirector / stopAllSe evidence
    },
    "AsyncFunctorThread OS quit-join occurs after Sequence direct Stage delete": {
        0xA2BBF4: 0xF9400400,  # AsyncFunctorThread D1 inner Thread
        0xA2BBFC: 0xF9402902,  # vtable +0x50
        0xA2BC00: 0x2A1F03E1,  # quitAndWaitDone(false)
        0xA2BC04: 0xD61F0040,  # tail to sead::Thread::quitAndWaitDoneSingleThread
        0xA2BC20: 0xF9400660,  # AsyncFunctorThread D0 inner Thread
        0xA2BC24: 0x2A1F03E1,  # false
        0xA2BC34: 0xF9402908,  # vtable +0x50
        0xA2BC38: 0xD63F0100,  # call quitAndWaitDone
        0x75AC18: 0xB940D668,  # sead::Thread::waitDone status
        0x75AC28: 0xF9407260,  # ThreadType*
        0x75AC2C: 0x941252E3,  # PLT -> nn::os::WaitThread
        0x75AC34: 0xB900D668,  # mark status 4
        0xA2BBD4: 0x39006268,  # AsyncFunctorThread set done byte
        0xA2BC84: 0x39406000,  # isDone reads byte only
        0x50AFF8: 0xD63F0100,  # E3 Stage direct deleting destructor
        0x50B018: 0xF940F260,  # helper after Scene
        0x50B040: 0xF940EA60,  # delete worker after Scene
        0x50B050: 0xD63F0100,  # worker deleting destructor
        0x50E4AC: 0xD63F0100,  # Hakoniwa Stage direct deleting destructor
        0x50E51C: 0xF9407A60,  # delete state after Scene
        0x50E52C: 0xD63F0100,  # state destructor
        0x511914: 0xF9401660,  # state+0x28 worker
        0x51192C: 0xD63F0100,  # worker destructor
    },
    "Actor CollisionParts uses current Heap allocator": {
        0x8DB588: 0x52802E00,  # first init 0x170 byte allocation
        0x8DB58C: 0x97F94593,  # BL _Znwm
        0x8DB698: 0x52802E00,  # second init 0x170
        0x8DB6B8: 0x97F94548,  # same _Znwm
        0x72CBF8: 0x94006525,  # operator new -> getCurrentHeap
        0x72CC04: 0xF9401903,  # heap vptr+0x30 allocator
        0x72CC08: 0x321D03E2,  # alignment 8
        0x72CC18: 0xD61F0060,  # BR heap allocator
        0x7460A8: 0xB9408900,  # current thread id
        0x7460AC: 0x9412A8EF,  # TLS/thread lookup
        0x7460B0: 0x9102C008,  # current heap at thread+0xB0
        0x7460B8: 0xF100001F,  # check nullable thread
        0x7460C0: 0xF9400100,  # read heap pointer
    },
    "borrowed geometry ownership and membership": {
        0x847598: 0xA9000FE1,  # search stores position and filter in check info
        0x8475A4: 0xF9400800,  # search uses base keeper
        0x8475B0: 0xF9402908,  # search virtual slot
        0x8475B8: 0xD63F0100,  # dispatch search
        0x8475CC: 0xF9000501,  # retain caller's array pointer
        0x8475D4: 0xF9000408,  # activate private keeper
        0x8475DC: 0xF9400808,  # restore base keeper
        0x8475E0: 0xF9000408,  # does not clear borrowed array pointer
        0x84A010: 0xF9400E95,  # old list owner
        0x84A020: 0xF9000E9F,  # clear old owner
        0x84A024: 0x97FB8DC7,  # remove from old list
        0x84A03C: 0xF9000E93,  # set new owner
        0x84A040: 0x97FB8DBA,  # insert into new list
        0x84B7B0: 0xF94006A8,  # keeper's borrowed array
        0x84B7E8: 0xF8787900,  # get borrowed CollisionParts
        0x84B800: 0x97FFF4E6,  # invoke collision on borrowed parts
    },
    "geometry search excludes special-purpose parts without a filter": {
        0x84AFA8: 0x9400082F,  # search calls isInvalidParts
        0x84AFBC: 0x94000845,  # search checks bounding-sphere distance
        0x84AFC4: 0xF9400268,  # candidate callback vtable
        0x84AFD4: 0xD63F0100,  # invoke candidate callback
        0x84D068: 0xF940A109,  # parts+0x140: special-purpose pointer
        0x84D06C: 0xB4000069,  # no special purpose: continue validity checks
        0x84D070: 0xF9400429,  # check-info+0x08: filter
        0x84D074: 0xB40002A9,  # special purpose and no filter: invalid
        0x84D078: 0x7942D109,  # collision validity flags
        0x84D090: 0xF9400420,  # optional filter
        0x84D094: 0xB4000160,
        0x84D0A4: 0xF9400129,  # filter virtual function
        0x84D0AC: 0xD63F0120,
        0x84D0C8: 0x320003E0,  # return invalid
    },
    "native camera search uses CameraMoveLimit filter": {
        0x973B00: 0xF000D813,  # static camera collision context
        0x973B04: 0x9136C273,
        0x973B10: 0x91002260,  # construct filter at context+8
        0x973B18: 0x94035850,
        0x9725B4: 0x9000D835,  # use the same context
        0x9725B8: 0x9136C2B5,
        0x972D64: 0x910022A3,  # pass its filter to search
        0x972D7C: 0x97FB6B5D,
        0xA49C6C: 0xF940A021,  # special-purpose name
        0xA49C70: 0xB4000141,  # null name: accepted
        0xA49C7C: 0x90006F60,  # CameraMoveLimit string page
        0xA49C80: 0x91290400,
        0xA49C84: 0x97F73761,  # al::isEqualString
        0xA49C88: 0x52000008,  # mismatch means invalid
        0xA49C98: 0x2A1F03E8,  # no special-purpose: valid
        0x817A08: 0x39400008,  # isEqualString reads both names
        0x817A0C: 0x39400029,
        0x817A14: 0x540000C1,  # mismatch
        0x817A20: 0x35FFFF48,  # compare until terminating null
    },
    "native camera and collision director execute registration phase": {
        0x847074: 0xF94007E1,  # CollisionDirector ctor receives ExecuteDirector*
        0x847078: 0x90008022,  # rodata page containing Japanese list name
        0x84707C: 0x913F5C42,  # name "コリジョンディレクター"
        0x847080: 0xAA1303E0,  # CollisionDirector as IUseExecutor
        0x847084: 0x94013260,  # registerExecutorUser -> 0x893A04
        0x847574: 0xF9400400,  # execute reads active keeper
        0x847580: 0xF9402D01,  # dispatches keeper movement
        0x831990: 0x14000001,  # CameraDirector::execute -> update
        0x833A30: 0x9404FA90,  # CameraPoser::movement -> CameraArrowCollider::update
        0xCA590: 0x94229FB8,   # FollowLimit::movement -> CameraArrowCollider::update
        0x9D0A6C: 0xF9404800,  # updateKitList gets LiveActorKit
        0xA69AFC: 0xF9401000,  # executeUpdateList gets ExecuteDirector
        0x891980: 0xA9BD57F6,  # ExecuteDirector::executeList entry
        0x4D1834: 0x940F0018,  # updateNormalStateExcludeGraphics -> ExecuteDirector::execute
        0x9105B4: 0x97FE04B8,  # LiveActorKit::update -> ExecuteDirector::execute
        0x972D7C: 0x97FB6B5D,  # CameraArrowCollider native range search
        0x972D94: 0x97FB6B6C,  # native PtrArray keeper activation
    },
    "native camera candidate buffer is 128 and silently saturates": {
        0x9721A0: 0xF8020C1F,  # this+0x20: zero PtrArray count/capacity header
        0x9721A4: 0x9100C262,  # this+0x30: in-object candidate pointer buffer
        0x9721A8: 0x321903E1,  # w1 = 0x80 (128 slots)
        0x9721AC: 0x97F6F01A,  # sead::PtrArrayImpl::setBuffer(128, this+0x30)
        0x72E214: 0x7100043F,  # setBuffer validates capacity >= 1
        0x72E220: 0xF9000402,  # stores pointer buffer into array+0x8
        0x72E224: 0x2900041F,  # stores count=0, capacity=w1
        0x972DDC: 0xF9401008,  # pushBack loads packed count/capacity
        0x972DE0: 0xD360FD09,  # upper 32 = capacity
        0x972DE4: 0x6B09011F,  # compare count/capacity
        0x972DE8: 0x540000EA,  # full -> return without error
        0x972DEC: 0xF9401409,  # candidate buffer pointer
        0x972DF4: 0xF8286921,  # store candidate
        0x972DF8: 0xB9402008,  # load count
        0x972DFC: 0x11000508,  # count+1
        0x972E00: 0xB9002008,  # save count
        0x972E04: 0xD65F03C0,  # return
    },
    "native camera sweep and scoped keeper restoration": {
        0x972B40: 0x39523668,  # skip-search flag
        0x972B44: 0x34000068,  # enter normal search if zero
        0x972B58: 0xB8020E9F,  # reset candidate count
        0x972B80: 0x1E260809,  # midpoint.x
        0x972B84: 0x1E26084A,  # midpoint.y
        0x972B88: 0x1E26088B,  # midpoint.z
        0x972BC8: 0xF9424268,  # four 12-byte offset vectors
        0x972C30: 0x2D418901,  # second offset
        0x972C90: 0x2D430901,  # third offset
        0x972CF0: 0x2D448901,  # fourth offset
        0x972D5C: 0x1E20CD00,  # maximum envelope distance
        0x972D7C: 0x97FB6B5D,  # native sphere search
        0x972D84: 0x97FB6B82,  # get previous PtrArray
        0x972D94: 0x97FB6B6C,  # activate current array
        0x972DB4: 0x97FB6B64,  # restore previous array
        0x972DBC: 0x97FB6B6D,  # or restore base keeper
    },
    "collision director executes active keeper movement": {
        0x847574: 0xF9400400,  # active keeper
        0x847580: 0xF9402D01,  # virtual movement
        0x847584: 0xD61F0020,  # tail branch
        0x84B284: 0x94000021,  # Octree recursive moving-parts refresh
        0x84B2A4: 0x7942D048,  # CollisionParts validity flags
        0x84B2C4: 0xF9000C5F,  # detach from previous list
        0x84B2D4: 0xB90012E8,  # old list count
        0x84B2E4: 0x97FFFDE6,  # loose-Octree reinsertion
        0x84B348: 0x97FFFB02,  # CollisionParts updating
        0x84B3D4: 0x97FFFB0A,  # move CollisionParts list
        0x84B9D8: 0xD65F03C0,  # PtrArray keeper movement is RET
    },
    "scene deletion and asynchronous worker ordering": {
        0x51186C: 0xF000CA0B,  # constructor loads functor target from GOT
        0x511874: 0xF947096B,
        0x5118A0: 0xA90057EA,  # functor vptr and target object
        0x5118A4: 0xA9017FEB,  # functor target method and adjustment
        0x5118A8: 0x9414687A,  # create asynchronous functor thread
        0x5118AC: 0xF90016B3,  # retain thread
        0x5119C4: 0xF9400C08,  # prepare: get owning sequence
        0x5119C8: 0xF9003D1F,  # clear its current scene pointer
        0x511A78: 0xF9401660,  # deletion state gets async worker
        0x511A7C: 0x94146874,  # start worker
        0xA2BBC0: 0xF9400A60,  # worker gets functor
        0xA2BBC8: 0xF9400108,  # functor virtual call
        0xA2BBCC: 0xD63F0100,
        0xA2BBD4: 0x39006268,  # worker marks done after functor
        0x511B54: 0xA9408408,  # functor gets target object and method
        0x511B5C: 0x8B890500,  # apply member-pointer this adjustment
        0x511B60: 0x36000069,  # virtual vs direct member method
        0x511B6C: 0xD61F0020,  # branch to method
        0x5118D4: 0xF9401260,  # deleteScene gets old scene
        0x5118E0: 0xF9400908,  # stage scene deleting-destructor slot
        0x5118E4: 0xD63F0100,
        0x5118E8: 0xF900127F,  # clear old scene after destructor
        0x5118F8: 0x1410965C,  # then destroy scene heap
        0x9372B8: 0x9404D0AE,  # scene heap, resource-heap branch
        0x9372EC: 0x1404D0A1,  # scene heap, non-resource branch
        0xA6B580: 0xF9400E60,  # MemorySystem gets scene heap
        0xA6B588: 0xF9401108,  # heap destruction virtual slot
        0xA6B58C: 0xD63F0100,
        0xA6B590: 0xF9000E7F,  # clears heap pointer afterwards
        0x50BB0C: 0xF9405A60,  # alternate E3 sequence gets its scene
        0x50BB18: 0xF9400908,  # alternate scene deleting-destructor slot
        0x50BB1C: 0xD63F0100,
        0x50BB60: 0x1410ADC2,  # alternate path destroys scene heap
    },
    "sequence movement precedes nerve update": {
        0x50F04C: 0x94138C05,  # HakoniwaSequence::update calls Sequence::update
        0x9F2070: 0xF9404260,  # next scene
        0x9F2078: 0xA907FE60,  # install next as base current scene
        0x9F2080: 0xF9403E60,  # otherwise use base current scene
        0x9F2088: 0x3940A008,  # scene alive check
        0x9F2094: 0xF9401908,  # scene movement virtual slot
        0x9F2098: 0xD63F0100,  # invoke scene movement
        0x9F20AC: 0x97FD9D4A,  # only then update sequence nerve
        0x5119C4: 0xF9400C08,  # deletion state owner
        0x5119C8: 0xF9003D1F,  # clear base Sequence::mCurrentScene
        0x510330: 0x94112BB0,  # sequence updates nested deletion state
        0x510334: 0x360003A0,  # waits for nested state completion
        0x510348: 0xF9005A7F,  # clear HakoniwaSequence's distinct scene field
    },
    "draw and chromakey share local camera arguments": {
        0x4CCEC8: 0x910103E3,  # add x3, sp, #0x40
        0x4CCECC: 0xD10383A4,  # sub x4, x29, #0xe0
        0x4CCED8: 0x2A1F03E1,  # mov w1, wzr
        0x4CCE10: 0x3600075A,  # tbz w26, #0, 0x4ccef8 (skip main draw)
        0x4CCEF8: 0x36000956,  # tbz w22, #0, 0x4cd020 (skip chromakey)
        0x4CCFF8: 0x910103E2,  # add x2, sp, #0x40
        0x4CCFFC: 0xD10383A3,  # sub x3, x29, #0xe0
        0x4CD1AC: 0x940A486D,  # destroy stack projection
        0x4CD1B4: 0x940A3AFE,  # destroy stack camera
        0x879634: 0xF9017003,  # str x3, [x0, #0x2e0]
        0x879638: 0xF9017404,  # str x4, [x0, #0x2e8]
    },
    "occlusion result influences effect state": {
        0x2BFA88: 0x941A35E3,  # bl ModelOcclusionQuery::getZPassCount
        0x2BFB10: 0x3900029F,  # strb wzr, [x20]
        0x2BFBB4: 0x39000288,  # strb w8, [x20]
    },
}


def verify(path):
    import lz4.block

    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != EXPECTED_NSO or raw[:4] != b"NSO0":
        raise ValueError("NSO identity mismatch; expected the verified 1.0.0 executable")
    flags = struct.unpack_from("<I", raw, 0x0C)[0]
    offset, address, size = struct.unpack_from("<III", raw, 0x10)
    compressed_size = struct.unpack_from("<I", raw, 0x60)[0]
    if not flags & 1 or address != 0 or offset + compressed_size > len(raw):
        raise ValueError("unexpected NSO text segment layout")
    text = lz4.block.decompress(raw[offset:offset + compressed_size], uncompressed_size=size)
    if len(text) != size or hashlib.sha256(text).hexdigest() != EXPECTED_TEXT:
        raise ValueError("text segment identity mismatch")
    ro_offset, ro_address, ro_size = struct.unpack_from("<III", raw, 0x20)
    ro_compressed_size = struct.unpack_from("<I", raw, 0x64)[0]
    if not flags & 2 or ro_address != 0xBF2000 or ro_offset + ro_compressed_size > len(raw):
        raise ValueError("unexpected NSO rodata segment layout")
    rodata = lz4.block.decompress(raw[ro_offset:ro_offset + ro_compressed_size], uncompressed_size=ro_size)
    if len(rodata) != ro_size or hashlib.sha256(rodata).hexdigest() != EXPECTED_RODATA:
        raise ValueError("rodata segment identity mismatch")
    name_offset = 0x1835A41 - ro_address
    if rodata[name_offset:name_offset + len(b"CameraMoveLimit\0")] != b"CameraMoveLimit\0":
        raise ValueError("camera collision filter name mismatch")
    data_offset, data_address, data_size = struct.unpack_from("<III", raw, 0x30)
    data_compressed_size = struct.unpack_from("<I", raw, 0x68)[0]
    if not flags & 4 or data_address != 0x1C4E000 or data_offset + data_compressed_size > len(raw):
        raise ValueError("unexpected NSO data segment layout")
    data = lz4.block.decompress(raw[data_offset:data_offset + data_compressed_size], uncompressed_size=data_size)
    if len(data) != data_size or hashlib.sha256(data).hexdigest() != EXPECTED_DATA:
        raise ValueError("data segment identity mismatch")
    ring_offset = 0x1DD9498 - data_address
    if struct.unpack_from("<QIIII", data, ring_offset) != (0x1DD94B0, 512, 0, 0, 0):
        raise ValueError("native initial collision ring header mismatch")
    print("PASS: native on-disk collision ring header (pointer, capacity and initial counters)")
    for address, expected in {
        0x1D8BB90: 0x4C85F8,  # StageScene primary vptr+0x10: deleting destructor
        0x1D8BBB0: 0x9CE604,  # StageScene primary vptr+0x30: movement
        0x1DD8218: 0x831990,  # CameraDirector execute dispatch slot
        0x1DD9448: 0x847574,  # CollisionDirector execute dispatch slot
        0x1D97808: 0x1D97288,  # Sequence Nerve key for delete state #1
        0x1D97288: 0x510D7C,  # Sequence Nerve execute #1
        0x1D97810: 0x1D972C8,  # Sequence Nerve key #2
        0x1D972C8: 0x510D84,  # Sequence Nerve execute #2
        0x1D97C18: 0x1D97B58,  # direct Delete state Nerve key
        0x1D97C20: 0x1D97B98,  # intermediate Nerve key
        0x1D97B98: 0x511B4C,  # intermediate Nerve entry
        0x1E54E00: 0x1D97A78,  # HakoniwaStateDeleteScene vtable origin
        0x1D97AB8: 0x9597D4,  # state virtual +0x30
        0x1D96CE8: 0x50DE74,  # E3 Nerve common-entry wrapper
        0x1D96D28: 0x50DE7C,  # E3 Nerve common-entry wrapper
        0x1D96D68: 0x50DE84,  # E3 Nerve common-entry wrapper
        0x1D96DA8: 0x50DE8C,  # E3 Nerve common-entry wrapper
        0x1D96DE8: 0x50DE94,  # E3 Nerve common-entry wrapper
        0x1D97B18: 0x511ABC,  # Hakoniwa prepare Nerve actual execute slot
        0x1D97B58: 0x511AEC,  # Hakoniwa delete Nerve actual execute slot
        0x1D97BD8: 0x511B54,  # delete-scene functor call operator
        0x1E54E08: 0x1D97BC8,  # delete-scene functor vtable
        0x1E54E10: 0x5118C4,  # delete-scene functor target method
        0x1DDC5D8: 0x84AF54,  # Octree vptr+0x50: sphere search
        0x1DDC620: 0x84B9C8,  # PtrArray keeper vptr+0x08: no-op add
        0x1E54DB0: 0x50A454,  # E3 helper resource worker A callback
        0x1E54DB8: 0x50A618,  # E3 helper WorldList worker B callback
        0x1E54DC0: 0x1D96418,  # E3Sequence vtable GOT
        0x1D96430: 0x50AF7C,  # E3Sequence normal destructor
        0x1D96438: 0x50B0C0,  # E3Sequence deleting destructor
        0x1E54DE0: 0x1D96FE0,  # HakoniwaSequence vtable GOT
        0x1D96FF8: 0x50E428,  # Hakoniwa normal destructor
        0x1D97000: 0x50E5B8,  # Hakoniwa deleting destructor
        0x1D96E68: 0x50DEA4,  # E3 DestroyToRebootEnd is separate Nerve
        0x1DCCF38: 0x75B120,  # sead::Thread active vptr+0x50 = quitAndWaitDone
        0x1E0E650: 0xA2BC08,  # al::AsyncFunctorThread active vptr+0x08 D0
        0x1E54DD0: 0x50B988,  # E3 first AsyncFunctorThread callback
        0x1E54DD8: 0x50BAFC,  # E3 delete AsyncFunctorThread callback
        0x1DFEFD8: 0x1DFEEE8,  # Nerve A pointer
        0x1DFEFE0: 0x1DFEF28,  # Nerve B pointer
        0x1DFEEE8: 0x9739CC,  # Nerve A execute
        0x1DFEF28: 0x973A60,  # Nerve B execute
        0x1DDC5C0: 0x84B188,  # Octree Arrow slot
        0x1DDC650: 0x84B798,  # PtrArray Arrow slot
    }.items():
        if struct.unpack_from("<Q", data, address - data_address)[0] != expected:
            raise ValueError(f"data vtable mismatch at {address:#x}")
    print("PASS: stage destructor and borrowed geometry native vtables")
    # The future callsite guard checks the complete StageScene::drawMain body,
    # not just its entry point. This digest detects changes; it is not a
    # cryptographic authenticity check.
    def fnv64(data):
        digest = 14695981039346656037
        for value in data:
            digest = ((digest ^ value) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
        return digest

    digest = fnv64(text[0x4CCAF8:0x4CCAF8 + 0xA7C])
    if digest != 0x9541537896B1D989:
        raise ValueError("StageScene::drawMain digest mismatch")
    if text[0x9C0060:0x9C0070].hex() != "ec0f1bfcebab006df51700f9e9a3016d" or \
       text[0x75C238:0x75C248].hex() != "ed33bb6deb2b016de923026df44f03a9":
        raise ValueError("native draw helper prefix mismatch")
    print("PASS: complete StageScene::drawMain digest and native helper prefixes")
    private_prefixes = {
        0x830EEC: "f50f1df8f44f01a9fd7b02a9fd830091",
        0x832478: "f44fbea9fd7b01a9fd430091f403012a",
        0x831F60: "002c40f973010014082c40f9010100f9",
        0x831F74: "082c40f9080540f901d922f8c0035fd6",
        0x831860: "ffc301d1fa6702a9f85f03a9f65704a9",
        0x0C7640: "f44fbea9fd7b01a9fd430091a1dd00d0",
        0x97215C: "f50f1df8f44f01a9fd7b02a9fd830091",
    }
    for address, expected in private_prefixes.items():
        if text[address:address + 16].hex() != expected:
            raise ValueError(f"private camera helper mismatch at {address:#x}")
    print("PASS: private camera native function prefixes")
    collision_functions = (
        (0x846950, 0x790, 0xA3C38C53196A370D),
        (0x891158, 0x024, 0x4B93666CBB03DD7D),
        (0x893A04, 0x010, 0x67634D62E6C1989F),
        (0x891698, 0x094, 0x4F9C2A2AA5C136E3),
    )
    for address, size, expected in collision_functions:
        if fnv64(text[address:address + size]) != expected:
            raise ValueError(f"private collision helper mismatch at {address:#x}")
    print("PASS: private collision constructor and executor code digests")
    scene_trace_sites = (
        (0x5118C4, 0x38, 0xB509057604737C23),
        (0x50BAFC, 0x7C, 0x53078A9531F9285E),
        (0x4C85F8, 0x24, 0xD522F60E182703A1),
        (0x511ABC, 0x30, 0xE1D86060AC9E47F2),
        (0x511AEC, 0x60, 0x401E99E89452EFB2),
        (0x50D330, 0xC0, 0xECF51321E0CD93B4),
        (0x50AF7C, 0x13C, 0xB12D2CF5389E2924),
        (0x50E428, 0x188, 0x92FA2FB290E31AED),
        (0x4C8474, 0x184, 0xDEB411F857C40599),
        (0x50D13C, 0x1F4, 0xFDC4A1D218D92B67),
    )
    for address, size, expected in scene_trace_sites:
        if fnv64(text[address:address + size]) != expected:
            raise ValueError(f"scene trace site mismatch at {address:#x}")
    print("PASS: complete scene trace hook site digests")
    for address, size, expected in ((0x831990, 8, 0x6348A66CF3573563),
                                    (0x847574, 0x18, 0x9C655480927F6869)):
        if fnv64(text[address:address + size]) != expected:
            raise ValueError(f"phase trace site mismatch at {address:#x}")
    print("PASS: camera/collision phase trace hook site digests and dispatch slots")
    for address, size, expected in ((0x972470, 0x96C, 0xE1670B086887353C),
                                    (0x84DAF0, 0x54, 0x66FA9FC9180A97ED),
                                    (0x972DDC, 0x2C, 0x2C733C7B0FB00D90)):
        if fnv64(text[address:address + size]) != expected:
            raise ValueError(f"camera search sphere call-site mismatch at {address:#x}")
    if struct.unpack_from("<I", text, 0x972D7C)[0] != 0x97FB6B5D:
        raise ValueError("camera search sphere original branch mismatch")
    print("PASS: native search sphere caller, callee and BL")
    # Direct B/BL callers of the delete-state setter: only the Sequence+0xf0
    # callsite configures w3=1; all other direct callsites configure w3=0.
    setter_target = 0x5119A8
    setter_calls = {0x510310, 0x5116FC, 0x5120B8, 0x51236C, 0x5123EC,
                    0x512A30, 0x512EA4, 0x513780, 0x513D64, 0x513DD4}
    found_calls = set()
    for pc in range(0, len(text) - 3, 4):
        word = struct.unpack_from("<I", text, pc)[0]
        if word & 0xFC000000 not in (0x14000000, 0x94000000):
            continue
        displacement = word & 0x3FFFFFF
        if displacement & 0x2000000:
            displacement -= 0x4000000
        if pc + 4 * displacement == setter_target:
            found_calls.add(pc)
    if found_calls != setter_calls:
        raise ValueError(f"delete-state setup direct caller set changed: {found_calls}")
    print("PASS: 10 native direct B/BL callers of delete-state configuration")
    # E3 caller graph: 5 E3 Nerves share early 0x50D13C;
    # E3 delete handler 0x50D330 and helper-finished 0x50A9D0 have one direct caller.
    e3_expected_callers = {
        0x50D13C: {0x50DE78, 0x50DE80, 0x50DE88, 0x50DE90, 0x50DE98},
        0x50D330: {0x50D1EC},
        0x50A9D0: {0x50D3C4},
    }
    e3_found_callers = {key: set() for key in e3_expected_callers}
    for pc in range(0, len(text) - 3, 4):
        word = struct.unpack_from("<I", text, pc)[0]
        if (word & 0xFC000000) not in (0x14000000, 0x94000000):
            continue
        displacement = word & 0x3FFFFFF
        if displacement & 0x2000000:
            displacement -= 0x4000000
        dest = pc + 4 * displacement
        if dest in e3_found_callers:
            e3_found_callers[dest].add(pc)
    if e3_found_callers != e3_expected_callers:
        raise ValueError(f"E3 worker/Nerve direct caller graph mismatch: {e3_found_callers}")
    print("PASS: E3 5 shared Nerve and 2 helper/delete direct callsite sets")

    # Check that five concrete E3 vptrs are ALL destroy-named Nerves.
    # Each native entry: ldr x0, [x1]; b common destroy routine.
    e3_destroy_rtti = (
        (0x1D96CE8, 0x50DE74, "N12_GLOBAL__N_128E3SequenceNrvDestroyToRebootE"),
        (0x1D96D28, 0x50DE7C, "N12_GLOBAL__N_127E3SequenceNrvDestroyToResetE"),
        (0x1D96D68, 0x50DE84, "N12_GLOBAL__N_126E3SequenceNrvDestroyToMissE"),
        (0x1D96DA8, 0x50DE8C, "N12_GLOBAL__N_120E3SequenceNrvDestroyE"),
        (0x1D96DE8, 0x50DE94, "N12_GLOBAL__N_128E3SequenceNrvDestroyToReloadE"),
    )
    for vptr, method, name in e3_destroy_rtti:
        actual_method = struct.unpack_from("<Q", data, vptr - data_address)[0]
        typeinfo = struct.unpack_from("<Q", data, vptr - 8 - data_address)[0]
        nameptr = struct.unpack_from("<Q", data, typeinfo + 8 - data_address)[0]
        offset = nameptr - ro_address
        actual_name = rodata[offset:rodata.index(b"\x00", offset)].decode("utf-8")
        w0, w1 = struct.unpack_from("<II", text, method)
        d = w1 & 0x3ffffff
        if d & 0x2000000:
            d -= 0x4000000
        if (actual_method != method or actual_name != name or w0 != 0xF9400020 or
                (w1 & 0xFC000000) != 0x14000000 or method + 4 + 4*d != 0x50D13C):
            raise ValueError(f"E3 destroy RTTI / shared entry mismatch at {vptr:#x}")
    helper_resource_names = {
        0x184F248: "LoadHomeStageResourceThread",
        0x184F264: "WolrdResourceThread",
        0x184F2D9: "プレイヤーモデル",
        0x184F2F2: "SandWorldHomeStageResource",
        0x184F30D: "CityWorldHomeStageResource",
        0x184F328: "SystemData/WorldList",
        0x184F33D: "WorldResource",
    }
    for address, name in helper_resource_names.items():
        offset = address - ro_address
        actual = rodata[offset:rodata.index(b"\x00", offset)].decode("utf-8")
        if actual != name:
            raise ValueError(f"E3 helper resource string mismatch at {address:#x}")
    print("PASS: 5 E3 Destroy Nerve RTTI names and 7 helper resource/thread names")
    native_e3_resource_functions = (
        (0x50D13C, 0x1F4, 0xFDC4A1D218D92B67),  # common early Destroy Nerve entry
        (0x50A454, 0x1C4, 0xB7F68825FEE4D947),  # home-stage resource worker
        (0x50A618, 0x15C, 0x2A521E4D8A9A2663),  # WorldList resource worker
    )
    for offset, size, expected in native_e3_resource_functions:
        if fnv64(text[offset:offset + size]) != expected:
            raise ValueError(f"E3 native Destroy/resource function fingerprint mismatch at {offset:#x}")
    print("PASS: E3 early Destroy gate and two resource worker full-function digests")
    # Two Sequence object destructors can delete owned Scene directly, without
    # entering their async delete-worker Nerve / early Destroy Nerve handlers.
    sequence_destructors = (
        (0x50AF7C, 0x13C, 0xB12D2CF5389E2924),
        (0x50E428, 0x188, 0x92FA2FB290E31AED),
        (0x50D3F0, 0x0FC, 0x4F4256999447923D),
    )
    for offset, size, expected in sequence_destructors:
        if fnv64(text[offset:offset + size]) != expected:
            raise ValueError(f"Sequence destructor/DestroyToRebootEnd hash mismatch at {offset:#x}")
    print("PASS: E3/Hakoniwa direct-delete destructor bodies and reboot-end body")
    # Cross-check all 15 E3 Nerve RTTI names with their executable entries.
    # Five of them dispatch to the common early Destroy handler; the
    # DestroyToRebootEnd Nerve has its own distinct execute body.
    all_e3_nerve_methods = (
        ("LoadStationedResource", 0x1D96B68, 0x50DDF4),
        ("PlayStage", 0x1D96BA8, 0x50DE4C),
        ("EndCard", 0x1D96BE8, 0x50DE54),
        ("StageSelect", 0x1D96C28, 0x50DE5C),
        ("Title", 0x1D96C68, 0x50DE64),
        ("LoadStage", 0x1D96CA8, 0x50DE6C),
        ("DestroyToReboot", 0x1D96CE8, 0x50DE74),
        ("DestroyToReset", 0x1D96D28, 0x50DE7C),
        ("DestroyToMiss", 0x1D96D68, 0x50DE84),
        ("Destroy", 0x1D96DA8, 0x50DE8C),
        ("DestroyToReload", 0x1D96DE8, 0x50DE94),
        ("Miss", 0x1D96E28, 0x50DE9C),
        ("DestroyToRebootEnd", 0x1D96E68, 0x50DEA4),
        ("MissCoinSub", 0x1D96EA8, 0x50DEAC),
        ("MissEnd", 0x1D96EE8, 0x50DEB4),
    )
    for state, vptr, expected_method in all_e3_nerve_methods:
        method = struct.unpack_from("<Q", data, vptr - data_address)[0]
        typeinfo = struct.unpack_from("<Q", data, vptr - 8 - data_address)[0]
        nameptr = struct.unpack_from("<Q", data, typeinfo + 8 - data_address)[0]
        nameoff = nameptr - ro_address
        actual_name = rodata[nameoff:rodata.index(b"\x00", nameoff)].decode("utf-8")
        fullname = "E3SequenceNrv" + state
        expected_name = f"N12_GLOBAL__N_1{len(fullname)}{fullname}E"
        if method != expected_method or actual_name != expected_name:
            raise ValueError(f"E3 {state} vptr/RTTI mismatch at {vptr:#x}")
    # The existing Stage deleting-destructor entry hook only covers +0x10.
    if (struct.unpack_from("<Q", data, 0x1D8BB88 - data_address)[0] != 0x4C8474 or
        struct.unpack_from("<Q", data, 0x1D8BB90 - data_address)[0] != 0x4C85F8):
        raise ValueError("StageScene normal/deleting destructor vtable mismatch")
    normal_dtor_callers = set()
    for pc in range(0, len(text) - 3, 4):
        word = struct.unpack_from("<I", text, pc)[0]
        if (word & 0xFC000000) not in (0x14000000, 0x94000000):
            continue
        d = word & 0x3FFFFFF
        if d & 0x2000000:
            d -= 0x4000000
        if pc + 4*d == 0x4C8474:
            normal_dtor_callers.add(pc)
    if normal_dtor_callers != {0x4C8608}:
        raise ValueError(f"StageScene normal destructor direct caller mismatch: {normal_dtor_callers}")
    print("PASS: all 15 E3 Nerve RTTI/vptr mappings and StageScene destructor coverage")
    # Actor-owned CollisionParts are constructed via two main-executable paths.
    actor_parts_ctor_callers = set()
    for pc in range(0, len(text) - 3, 4):
        w = struct.unpack_from("<I", text, pc)[0]
        if (w & 0xFC000000) not in (0x14000000, 0x94000000):
            continue
        d = w & 0x3FFFFFF
        if d & 0x2000000:
            d -= 0x4000000
        if pc + 4*d == 0x847608:
            actor_parts_ctor_callers.add(pc)
    if actor_parts_ctor_callers != {0x8DB59C, 0x8DB6C8}:
        raise ValueError(f"Actor CollisionParts ctor caller set mismatch: {actor_parts_ctor_callers}")
    native_actor_lifetime = (
        (0x8DB2B4, 0x36C, 0x9351574ABD10DCB8),
        (0x8DB674, 0x0D8, 0x22C6A31B7AA28DCB),
        (0x90D53C, 0x160, 0x8E3D605423EECC80),
        (0x90D6A8, 0x160, 0x36C2F13016AF6DE4),
    )
    for start, size, expected in native_actor_lifetime:
        if fnv64(text[start:start + size]) != expected:
            raise ValueError(f"Actor native collision lifetime digest mismatch at {start:#x}")
    print("PASS: 2 Actor parts ctor paths and Alive/Dead validity function digests")
    # Both Actor init sites use the ordinary operator new(size_t), which
    # reads a per-thread current sead::HeapMgr heap rather than a fixed Stage heap arg.
    operator_new_calls = {
        0x8DB58C: 0x72CBD8,
        0x8DB6B8: 0x72CBD8,
        0x72CBF8: 0x74608C,
    }
    for caller, expected in operator_new_calls.items():
        instruction = struct.unpack_from("<I", text, caller)[0]
        disp = instruction & 0x3FFFFFF
        if disp & 0x2000000:
            disp -= 0x4000000
        if (instruction & 0xFC000000) != 0x94000000 or caller + 4*disp != expected:
            raise ValueError(f"Actor CollisionParts operator new current heap call mismatch: {caller:#x}")
    print("PASS: 2 Actor parts allocation sites and _Znwm current-heap call targets")

    # Independent cross-layer verification of AudioDirector audio finalization.
    expected_audio_symbols = {
        0x9CE52C: "_ZN2al5SceneD1Ev",
        0x80C130: "_ZN2al13AudioDirector41startFinalizeUnsafeModuleInParallelThreadEv",
        0x80C178: "_ZN2al13AudioDirector42updateFinalizeUnsafeModuleInParallelThreadEv",
        0x80C1BC: "_ZN2al13AudioDirector39isFinalizedUnsafeModuleInParallelThreadEv",
        0x80C1DC: "_ZN2al13AudioDirector8finalizeEv",
        0x80D4C4: "_ZN2al21AudioEffectController18startAsyncFinalizeEi",
        0x80D518: "_ZN2al21AudioEffectController19updateAsyncFinalizeEv",
        0x80D528: "_ZN2al21AudioEffectController8finalizeEv",
        0x9D0F5C: "_ZN2al9stopAllSeEPKNS_5SceneEj",
        0x9E2260: "_ZN12alSeFunction9stopAllSeEPKN2al13AudioDirectorEj",
        0x9EDA18: "_ZN2al19SePlayerGroupKeeper7stopAllEjbPKcS2_",
        0xA83868: "_ZN2al13SePlayerGroup7stopAllEjbPKcS2_",
        0xA9615C: "_ZN2al8SePlayer7stopAllEiPKc",
        0xA9798C: "_ZN2al9SeRequest4stopEi",
    }
    def nso_va_read(address, length):
        for base, segment in ((0, text), (ro_address, rodata), (data_address, data)):
            if base <= address and address + length <= base + len(segment):
                return segment[address-base:address-base+length]
        raise ValueError(f"NSO virtual address outside segments: {address:#x}")
    mod0 = struct.unpack_from("<I", text, 4)[0]
    if nso_va_read(mod0, 4) != b"MOD0":
        raise ValueError("NSO MOD0 dynamic symbols unavailable")
    dynamic = mod0 + struct.unpack_from("<I", nso_va_read(mod0+4, 4))[0]
    tags = {}
    for i in range(256):
        tag, value = struct.unpack("<QQ", nso_va_read(dynamic+16*i, 16))
        if tag == 0:
            break
        tags[tag] = value
    count = struct.unpack("<II", nso_va_read(tags[4], 8))[1]
    symbol_table = nso_va_read(tags[6], count*24)
    names_table = nso_va_read(tags[5], tags[10])
    found = {}
    for i in range(count):
        name_offset, info, other, section, address, size = struct.unpack_from("<IBBHQQ",symbol_table, i*24)
        if address not in expected_audio_symbols or not name_offset:
            continue
        end = names_table.find(b"\x00", name_offset)
        found.setdefault(address, set()).add(names_table[name_offset:end].decode("utf-8"))
    for address, name in expected_audio_symbols.items():
        if name not in found.get(address, set()):
            raise ValueError(f"Audio/SE native dynamic symbol mismatch at {address:#x}: {name}")
    audio_targets = {
        0x9CE568: 0x80C1DC,
        0x80C14C: 0x80D4C4,
        0x80C190: 0x80D518,
        0x511A18: 0x80C130,
        0x511A20: 0x80C178,
        0x511A28: 0x80C1BC,
        0x511A38: 0x9D0F5C,
        0x9D0F68: 0x9E2260,
        0x9E2278: 0x9EDA18,
        0x50D174: 0x9D0F5C,
        0x50D18C: 0x80C130,
        0x50D37C: 0x80C178,
        0x50D384: 0x80C1BC,
        0x50AFC0: 0x80C1BC,
        0x50AFCC: 0x80C130,
        0x50AFD8: 0x80C178,
        0x50AFE0: 0x80C1BC,
        0x50E46C: 0x80C1BC,
        0x50E478: 0x80C130,
        0x50E484: 0x80C178,
        0x50E494: 0x80C1BC,
    }
    for pc, expected in audio_targets.items():
        word = struct.unpack_from("<I", text, pc)[0]
        if (word & 0xFC000000) not in (0x14000000, 0x94000000):
            raise ValueError(f"Audio native B/BL opcode mismatch at {pc:#x}")
        disp = word & 0x3FFFFFF
        if disp & 0x2000000:
            disp -= 0x4000000
        if pc + 4*disp != expected:
            raise ValueError(f"Audio native call target mismatch at {pc:#x}")
    print("PASS: 14 Audio/SE symbols and 21 native audio finalization/stopAllSe branch targets")

    # Complete direct B/BL callgraph for the E3 Destroy prelude, plus
    # rs::procForRestart(AudioDirector*, AudioDirector*, bool).
    e3_destroy_prelude_calls = {
        0x50D150: 0x959CC8,
        0x50D15C: 0x52B3E8,
        0x50D174: 0x9D0F5C,
        0x50D18C: 0x80C130,
        0x50D1A4: 0x959C58,
        0x50D1B4: 0x959C58,
        0x50D1C4: 0x959C58,
        0x50D1D4: 0x8257A0,
        0x50D1E4: 0x7258,
    }
    audio_restart_calls = {
        0x7284: 0x809DA0,
        0x728C: 0x809EE8,
        0x72A0: 0x82CFC0,
        0x72AC: 0x82F954,
        0x72BC: 0x812020,
        0x72C4: 0x8120E8,
        0x72D8: 0x812020,
        0x72EC: 0x8120E8,
    }
    for start, end, expected in ((0x50D13C, 0x50D1EC, e3_destroy_prelude_calls),
                                 (0x7258, 0x72F0, audio_restart_calls)):
        actual = {}
        for pc in range(start, end, 4):
            word = struct.unpack_from("<I", text, pc)[0]
            if word & 0xFC000000 not in (0x14000000, 0x94000000):
                continue
            disp = word & 0x3FFFFFF
            if disp & 0x2000000:
                disp -= 0x4000000
            actual[pc] = pc + 4*disp
        if actual != expected:
            raise ValueError(f"E3 pre-handler audio/restart direct-callgraph mismatch at {start:#x}: {actual}")
    expected_prelude_symbols = {
        0x959CC8: "_ZN2al11isFirstStepEPKNS_9IUseNerveE",
        0x52B3E8: "_ZN16GameDataFunction19isPlayDemoWorldWarpE22GameDataHolderAccessor",
        0x959C58: "_ZN2al7isNerveEPKNS_9IUseNerveEPKNS_5NerveE",
        0x8257A0: "_ZN2al10stopAllBgmEPKNS_15IUseAudioKeeperEi",
        0x7258: "_ZN2rs14procForRestartEPKN2al13AudioDirectorES3_b",
        0x809DA0: "_ZN21alAudioSystemFunction12stopAllSoundEPKN2al13AudioDirectorEib",
        0x809EE8: "_ZN21alAudioSystemFunction28clearBgmDataForStepOverSceneEPKN2al13AudioDirectorE",
        0x82CFC0: "_ZN2al20BgmSituationDirector5clearEv",
        0x82F954: "_ZN2al21Bgm3DParamsController7start3DEv",
        0x812020: "_ZN2al20AudioDuckingDirector8finalizeEv",
        0x8120E8: "_ZN2al20AudioDuckingDirector12startDuckingEv",
    }
    for addr, name in expected_prelude_symbols.items():
        if name in found.get(addr, set()):
            continue
        # The earlier symbol pass kept only Audio symbols; check the same
        # already decoded MOD0 dynamic symbol table for the extra target.
        matches = set()
        for i in range(count):
            name_offset, info, other, section, address, size = struct.unpack_from(
                "<IBBHQQ", symbol_table, i*24)
            if address != addr or not name_offset:
                continue
            end = names_table.find(b"\x00", name_offset)
            matches.add(names_table[name_offset:end].decode("utf-8"))
        if name not in matches:
            raise ValueError(f"E3 pre-handler native symbol mismatch at {addr:#x}: {name}")
    print("PASS: E3 pre-DeleteState 9 B/BL and restart 8 B/BL with 11 target symbols")
    # AsyncFunctorThread deleting destructor invokes the *virtual*
    # sead::Thread::quitAndWaitDoneSingleThread(false), which first quits then
    # joins via nn::os::WaitThread. It is not just an isDone() byte read.
    native_async_join = (
        (0xA2BBE4, 0x24, 0x594128BC2E57797E),
        (0xA2BC08, 0x44, 0x3225975155CE8A72),
        (0x75B120, 0x38, 0x2A79A79B81E5AA77),
        (0x75AC08, 0x3C, 0x791412546E9915E1),
    )
    for offset, size, expected in native_async_join:
        if fnv64(text[offset:offset + size]) != expected:
            raise ValueError(f"AsyncFunctorThread/sead join function mismatch at {offset:#x}")
    wait_thread_got = 0x1E4DA98
    found_wait_thread = []
    for i in range(tags[2] // 24):
        addr, info, addend = struct.unpack("<QQq", nso_va_read(tags[23] + i*24, 24))
        if addr != wait_thread_got:
            continue
        symbol_index = info >> 32
        symbol_name_offset = struct.unpack("<I", nso_va_read(tags[6] + symbol_index*24, 4))[0]
        ending = names_table.find(b"\x00", symbol_name_offset)
        found_wait_thread.append(names_table[symbol_name_offset:ending].decode("utf-8"))
    if found_wait_thread != ["_ZN2nn2os10WaitThreadEPNS0_10ThreadTypeE"]:
        raise ValueError(f"OS WaitThread PLT/GOT relocation mismatch: {found_wait_thread}")
    print("PASS: AsyncFunctorThread quitAndWaitDone OS import and four native function digests")









    # Standalone methods 0x5119C4/0x511A60 are not Nerve vtable dispatch targets.
    # Check the full inlined Nerve entries as well as their .data vptr values.
    native_nerve_entries = (
        (0x511ABC, 0x30, 0xE1D86060AC9E47F2),
        (0x511AEC, 0x60, 0x401E99E89452EFB2),
    )
    for address, size, expected in native_nerve_entries:
        if fnv64(text[address:address + size]) != expected:
            raise ValueError(f"Hakoniwa native Nerve dispatch entry mismatch at {address:#x}")
    print("PASS: actual Hakoniwa pre-delete Nerve execute entry digests")

    for label, checks in CHECKS.items():
        for address, expected in checks.items():
            actual = struct.unpack_from("<I", text, address)[0]
            if actual != expected:
                raise ValueError(f"{label}: instruction mismatch at {address:#x}")
        print(f"PASS: {label} ({len(checks)} instructions)")
    print("Static evidence only: runtime isolation and TAS determinism remain unverified.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("nso", type=Path, help="local SMO 1.0.0 main NSO")
    args = parser.parse_args()
    try:
        verify(args.nso)
    except (ImportError, OSError, ValueError, struct.error) as error:
        print(f"Verification failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
