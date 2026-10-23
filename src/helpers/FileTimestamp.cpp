#include "helpers/FileTimestamp.h"

#include "hk/ro/RoUtil.h"

#include "helpers/ModuleExportLookup.h"

namespace FileTimestamp {
FileMonitor::TimeResult read(const char* path, std::uint64_t& modified) {
    // Resolve once, after modules are loaded. Never make this optional API a startup import.
    static const auto function = []() -> Function {
        for (size_t i = 0; i < hk::ro::getNumModules(); ++i) {
            const auto* module = hk::ro::getModuleByIndex(i);
            if (!module || !module->getNnModule())
                continue;
            const auto text = module->text(), rodata = module->rodata(), data = module->data();
            ModuleExportLookup::Module view{{text.start(), text.size()},
                                            {rodata.start(), rodata.size()},
                                            {data.start(), data.size()},
                                            reinterpret_cast<uintptr_t>(module->getNnModule()->m_pDynamicSection)};
            if (const auto address = ModuleExportLookup::find(view, "_ZN2nn2fs24GetFileTimeStampForDebugEPNS0_13FileTimeStampEPKc"))
                return reinterpret_cast<Function>(address);
        }
        return nullptr;
    }();
    return readWith(function, path, modified);
}
}  // namespace FileTimestamp
