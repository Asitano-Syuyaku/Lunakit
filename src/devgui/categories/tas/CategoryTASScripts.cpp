#include "devgui/categories/tas/CategoryTASScripts.h"

#include "sead/prim/seadSafeString.h"

#include "imgui.h"
#include "smo-tas/STAS.h"

CategoryTASScripts::CategoryTASScripts(const char* catName, const char* catDesc, sead::Heap* heap) : CategoryBase(catName, catDesc, heap) {}

void CategoryTASScripts::updateCatDisplay() {
    CategoryBase::updateCatDisplay();
    auto* tas = STAS::instance();
    if (!tas)
        return;

    ImGui::BeginChild("Scripts", ImVec2(0, -(ImGui::GetFontSize() * 8.5)), true);
    s64 entryCount = tas->getEntryCount();
    nn::fs::DirectoryEntry* entries = tas->getScripts();
    // Draw the whole list every frame: stopping early shrinks the child's content
    // for that frame and ImGui clamps the scroll position back towards the top.
    // Load after the list, since loading rescans the directory and frees `entries`.
    s64 clicked = -1;
    for (int i = 0; i < entryCount; i++) {
        sead::FormatFixedSafeString<0x20> a("TASScript%d", i);
        ImGui::PushID(a.cstr());
        if (ImGui::Button(entries[i].mName) && clicked < 0)
            clicked = i;
        ImGui::PopID();
    }
    ImGui::EndChild();

    if (clicked >= 0) {
        const nn::fs::DirectoryEntry entry = entries[clicked];
        tas->setScript(entry);
        tas->tryLoadScript();
    }
}
