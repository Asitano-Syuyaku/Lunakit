#pragma once

void exlSetupSettingsHooks();
void exlSetupDemoHooks();

[[nodiscard]] bool installSettingsHooks130();
bool installDemoSettings130();

// 1.0.0 and 1.3.0. Each installs all of its call sites or none.
[[nodiscard]] bool installFirstVisitExit();
[[nodiscard]] bool installNoDamageContacts();
