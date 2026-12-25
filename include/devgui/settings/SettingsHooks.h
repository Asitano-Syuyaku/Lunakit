#pragma once

void exlSetupSettingsHooks();
void exlSetupDemoHooks();

[[nodiscard]] bool installSettingsHooks130();
bool installDemoSettings130();

// 1.0.0 and 1.3.0. Each installs all of its call sites or none.
[[nodiscard]] bool installFirstVisitExit();
[[nodiscard]] bool installNoDamageContacts();
// ZL and ZR move a capture held by Noclip instead of ending it. Without this, Noclip ends captures.
[[nodiscard]] bool installCaptureNoclip();
bool isCaptureNoclipReady();
// Seeds the ocean waves of the next stage load from the settings instead of the system tick.
[[nodiscard]] bool installOceanWaveSeed();
bool isOceanWaveSeedReady();
[[nodiscard]] bool installLeafWind();
bool isLeafWindReady();
