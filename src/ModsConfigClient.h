#pragma once

// DIAMOND's client of Mods Config FO4 VR's native API. ModsConfigFO4Api.h beside
// it is Mods Config's own client header, copied as is: refresh it from Mods
// Config's src/api/ when its API grows, never edit it.
//
// The client connects under "DIAMOND", the modName of DIAMOND's page
// (data/mod/ModsConfigFO4/Config/DIAMOND/spec.json). Each change of a setting
// becomes a preview value in Configuration; its Discard and the menu closing
// end it, and a Save ends every preview and reads DIAMOND.toml again, which
// Mods Config wrote in place. Without Mods Config nothing is called.
//
// Threads: Mods Config calls on the game's main thread, which is also ROCK's
// frame thread where DIAMOND reads pouchPageShown; connect runs there too.
namespace diamond::mods_config_client {
    // From F4SE's kPostLoad on, once Configuration is initialized.
    void connect() noexcept;
    // Frame thread: the menu is open, not minimized, on a page of the pouch,
    // so the pouch shows its outline and panel while the player places it.
    [[nodiscard]] bool pouchPageShown() noexcept;
}
