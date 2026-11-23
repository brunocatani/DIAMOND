#pragma once
#include <array>
#include <cstdint>
#include <string_view>

// DIAMOND configuration: DIAMOND.dll exports kQueryExport. DIAMOND owns
// DIAMOND.toml in Documents\My Games\Fallout4VR\Mods_Config\DIAMOND; other mods
// read and change its options only through this table. Major 1 (the DIAMOND.ini
// page and its DIAMONDAPI_ReloadSettingsV1 export) is retired: the export
// refuses it and returns null.
namespace diamond::configuration {
    inline constexpr std::uint32_t kMajor = 2;
    inline constexpr std::uint32_t kMinor = 0;
    inline constexpr char kQueryExport[] = "DIAMOND_GetConfiguration";

    // Toggle: 0 or 1. Number: minimum to maximum, moved by step. Choice: the
    // index of one of its choices; the file holds the choice's name.
    enum class Type : std::uint32_t { Toggle, Number, Choice };

    enum class Setting : std::uint32_t {
        PouchEnabled, PouchUp, PouchForward, PouchLeft, PouchRotationX, PouchRotationY, PouchRotationZ, PouchScale,
        PickupCenterX, PickupCenterY, PickupCenterZ, PickupHalfWidth, PickupHalfHeight, PickupHalfDepth, PickupOutline,
        Haptics, HapticIntensity, HapticInterval,
        IndicatorShow, IndicatorStatus, IndicatorMagazines, IndicatorRounds, IndicatorColor, IndicatorStatusColors,
        IndicatorSize, IndicatorOpacity, IndicatorRight, IndicatorUp, IndicatorOutward, IndicatorTilt, IndicatorTurn,
        IndicatorRoll, IndicatorFacePlayer,
        MagazineEnabled, MagazineShowOn, MagazineStyle, MagazineCapacity, MagazineCaliber, MagazineColor,
        MagazineFillColors, MagazineLowPercent, MagazineSize, MagazineOpacity, MagazineHeight, MagazineHidePrompt,
        WeaponChamberCartridge, WeaponNoMagazineLabel, WeaponReserve, WeaponFillColors, WeaponLowPercent,
    };
    enum class Status : std::uint32_t { Ok, NotReady, InvalidArgument, IoError, InternalError };

    // When a pouch part shows: never, while the drawing hand is inside the
    // pickup area, while it is near the pouch, or whenever the pouch shows.
    inline constexpr std::array<const char*, 4> kVisibility{ "Never", "Inside", "Near", "Always" };
    enum class Visibility : std::uint32_t { Never, Inside, Near, Always };
    // Theme follows the RPS UI theme; the others are fixed colours.
    inline constexpr std::array<const char*, 11> kIndicatorColors{
        "Theme", "White", "Amber", "Green", "Cyan", "Blue", "Red", "Orange", "Yellow", "Pink", "Purple" };
    inline constexpr std::array<const char*, 10> kCounterColors{
        "White", "Amber", "Green", "Cyan", "Blue", "Red", "Orange", "Yellow", "Pink", "Purple" };
    inline constexpr std::array<const char*, 2> kShowOn{ "Held", "HeldOrAimed" };
    enum class ShowOn : std::uint32_t { Held, HeldOrAimed };
    // RPS UI's number styles: one number; the Fallout HUD counter (the rounds
    // over the capacity); the HUD counter inside its brackets.
    inline constexpr std::array<const char*, 3> kCounterStyles{ "Plain", "Hud", "HudBracketed" };
    enum class CounterStyle : std::uint32_t { Plain, Hud, HudBracketed };
    inline constexpr std::array<const char*, 2> kReserveUnits{ "Rounds", "Magazines" };
    enum class ReserveUnit : std::uint32_t { Rounds, Magazines };

    struct Metadata {
        Setting id;
        Type type;
        const char* table;
        const char* category;
        const char* key;
        const char* label;
        float defaultValue;
        float minimum;
        float maximum;
        float step;
        const char* const* choices;
        std::uint32_t choiceCount;
        const char* description;
    };
    namespace detail {
        constexpr Metadata toggle(Setting id, const char* table, const char* category, const char* key, const char* label,
            bool on, const char* description) {
            return { id, Type::Toggle, table, category, key, label, on ? 1.0f : 0.0f, 0.0f, 1.0f, 1.0f, nullptr, 0, description };
        }
        constexpr Metadata number(Setting id, const char* table, const char* category, const char* key, const char* label,
            float value, float minimum, float maximum, float step, const char* description) {
            return { id, Type::Number, table, category, key, label, value, minimum, maximum, step, nullptr, 0, description };
        }
        template <std::size_t N>
        constexpr Metadata choice(Setting id, const char* table, const char* category, const char* key, const char* label,
            const std::array<const char*, N>& choices, std::uint32_t value, const char* description) {
            return { id, Type::Choice, table, category, key, label, static_cast<float>(value), 0.0f, static_cast<float>(N - 1), 1.0f,
                choices.data(), static_cast<std::uint32_t>(N), description };
        }
        inline constexpr char kPouch[] = "01. Ammo Pouch";
        inline constexpr char kPickup[] = "02. Pouch Pickup";
        inline constexpr char kFeedback[] = "03. Pouch Feedback";
        inline constexpr char kIndicator[] = "04. Pouch Indicator";
        inline constexpr char kMagazine[] = "05. Magazine Counter";
        inline constexpr char kWeapon[] = "06. Weapon Counter";
    }

    // In file order; kSettings[n].id == Setting(n).
    inline constexpr std::array kSettings{
        detail::toggle(Setting::PouchEnabled, "Pouch", detail::kPouch, "Enabled", "Show the ammo pouch", true,
            "The ammo pouch on your chest. Reach into it with a free hand and grab to draw a magazine for the weapon you are reloading."),
        detail::number(Setting::PouchUp, "Pouch", detail::kPouch, "Up", "Height", 6.7656f, -80.0f, 80.0f, 0.1f,
            "How high the pouch sits on your chest, in game units."),
        detail::number(Setting::PouchForward, "Pouch", detail::kPouch, "Forward", "Forward / back", 9.8f, -80.0f, 80.0f, 0.1f,
            "How far in front of your chest the pouch sits, in game units."),
        detail::number(Setting::PouchLeft, "Pouch", detail::kPouch, "Left", "Left / right", 7.8844f, -80.0f, 80.0f, 0.1f,
            "How far to the left of your chest's centre the pouch sits, in game units."),
        detail::number(Setting::PouchRotationX, "Pouch", detail::kPouch, "RotationX", "Rotate X", 0.0f, -180.0f, 180.0f, 1.0f,
            "Turns the pouch around its X axis, in degrees."),
        detail::number(Setting::PouchRotationY, "Pouch", detail::kPouch, "RotationY", "Rotate Y", 0.0f, -180.0f, 180.0f, 1.0f,
            "Turns the pouch around its Y axis, in degrees."),
        detail::number(Setting::PouchRotationZ, "Pouch", detail::kPouch, "RotationZ", "Rotate Z", 0.0f, -180.0f, 180.0f, 1.0f,
            "Turns the pouch around its Z axis, in degrees."),
        detail::number(Setting::PouchScale, "Pouch", detail::kPouch, "Scale", "Pouch size", 0.8f, 0.1f, 3.0f, 0.05f,
            "The pouch's size. Its pickup area grows and shrinks with it."),

        detail::number(Setting::PickupCenterX, "Pouch.Pickup", detail::kPickup, "CenterX", "Pickup centre X", 0.0f, -30.0f, 30.0f, 0.1f,
            "Moves the pickup area along the pouch's X axis, in pouch units (game units at size 1)."),
        detail::number(Setting::PickupCenterY, "Pouch.Pickup", detail::kPickup, "CenterY", "Pickup centre Y", 4.0f, -30.0f, 30.0f, 0.1f,
            "Moves the pickup area along the pouch's Y axis, in pouch units."),
        detail::number(Setting::PickupCenterZ, "Pouch.Pickup", detail::kPickup, "CenterZ", "Pickup centre Z", 3.0f, -30.0f, 30.0f, 0.1f,
            "Moves the pickup area along the pouch's Z axis, in pouch units."),
        detail::number(Setting::PickupHalfWidth, "Pouch.Pickup", detail::kPickup, "HalfWidth", "Pickup half width", 4.0f, 1.0f, 30.0f, 0.1f,
            "Half the pickup area's width, in pouch units."),
        detail::number(Setting::PickupHalfHeight, "Pouch.Pickup", detail::kPickup, "HalfHeight", "Pickup half height", 3.0f, 1.0f, 30.0f, 0.1f,
            "Half the pickup area's height, in pouch units."),
        detail::number(Setting::PickupHalfDepth, "Pouch.Pickup", detail::kPickup, "HalfDepth", "Pickup half depth", 3.0f, 1.0f, 30.0f, 0.1f,
            "Half the pickup area's depth, in pouch units."),
        detail::choice(Setting::PickupOutline, "Pouch.Pickup", detail::kPickup, "Outline", "Pickup outline", kVisibility,
            static_cast<std::uint32_t>(Visibility::Near),
            "When the pickup area's box is drawn: Never; Inside, while your drawing hand is in it; Near, while that hand is near the pouch; Always. It turns green when a magazine is ready and amber when your hand is busy."),

        detail::toggle(Setting::Haptics, "Pouch.Feedback", detail::kFeedback, "Haptics", "Pouch vibration", true,
            "Your drawing hand vibrates while it is in the pickup area and a magazine is ready."),
        detail::number(Setting::HapticIntensity, "Pouch.Feedback", detail::kFeedback, "HapticIntensity", "Vibration strength", 0.35f, 0.0f, 1.0f, 0.01f,
            "How strong the pouch vibration is."),
        detail::number(Setting::HapticInterval, "Pouch.Feedback", detail::kFeedback, "HapticIntervalSeconds", "Vibration interval", 0.12f, 0.05f, 1.0f, 0.01f,
            "Seconds between the pouch's vibration pulses."),

        detail::choice(Setting::IndicatorShow, "Pouch.Indicator", detail::kIndicator, "Show", "Show the indicator", kVisibility,
            static_cast<std::uint32_t>(Visibility::Near),
            "When the panel beside the pouch shows: Never; Inside, while your drawing hand is in the pickup area; Near, while that hand is near the pouch; Always."),
        detail::toggle(Setting::IndicatorStatus, "Pouch.Indicator", detail::kIndicator, "ShowStatus", "Show what to do", true,
            "The panel says what the pouch needs: reach in, grab, free your hand, or that no magazine is left."),
        detail::toggle(Setting::IndicatorMagazines, "Pouch.Indicator", detail::kIndicator, "ShowMagazines", "Show magazines left", true,
            "The panel counts the full magazines your loose rounds still fill for the weapon you are reloading."),
        detail::toggle(Setting::IndicatorRounds, "Pouch.Indicator", detail::kIndicator, "ShowRounds", "Show rounds left", false,
            "The panel counts your loose rounds for the weapon you are reloading."),
        detail::choice(Setting::IndicatorColor, "Pouch.Indicator", detail::kIndicator, "Color", "Indicator colour", kIndicatorColors, 0,
            "The panel's colour. Theme follows the RPS UI theme."),
        detail::toggle(Setting::IndicatorStatusColors, "Pouch.Indicator", detail::kIndicator, "StatusColors", "Status colours", true,
            "The panel turns green when a magazine is ready, amber while your hand is busy and red when none is left. Off keeps one colour."),
        detail::number(Setting::IndicatorSize, "Pouch.Indicator", detail::kIndicator, "Size", "Indicator size", 1.0f, 0.25f, 3.0f, 0.05f,
            "The panel's size."),
        detail::number(Setting::IndicatorOpacity, "Pouch.Indicator", detail::kIndicator, "Opacity", "Indicator opacity", 0.8f, 0.1f, 1.0f, 0.05f,
            "How opaque the panel is."),
        detail::number(Setting::IndicatorRight, "Pouch.Indicator", detail::kIndicator, "Right", "Indicator right / left", 0.0f, -50.0f, 50.0f, 0.1f,
            "Moves the panel right from the pickup area's centre, in game units."),
        detail::number(Setting::IndicatorUp, "Pouch.Indicator", detail::kIndicator, "Up", "Indicator up / down", 0.0f, -50.0f, 50.0f, 0.1f,
            "Moves the panel up from the pickup area's centre, in game units."),
        detail::number(Setting::IndicatorOutward, "Pouch.Indicator", detail::kIndicator, "Outward", "Indicator outward", 8.0f, -50.0f, 50.0f, 0.1f,
            "Moves the panel toward you from the pickup area's centre, in game units."),
        detail::number(Setting::IndicatorTilt, "Pouch.Indicator", detail::kIndicator, "TiltDegrees", "Indicator tilt", 0.0f, -180.0f, 180.0f, 1.0f,
            "Tilts the panel around its right axis, in degrees."),
        detail::number(Setting::IndicatorTurn, "Pouch.Indicator", detail::kIndicator, "TurnDegrees", "Indicator turn", 0.0f, -180.0f, 180.0f, 1.0f,
            "Turns the panel around its up axis, in degrees."),
        detail::number(Setting::IndicatorRoll, "Pouch.Indicator", detail::kIndicator, "RollDegrees", "Indicator roll", 0.0f, -180.0f, 180.0f, 1.0f,
            "Rolls the panel around its front axis, in degrees."),
        detail::toggle(Setting::IndicatorFacePlayer, "Pouch.Indicator", detail::kIndicator, "FacePlayer", "Indicator faces you", true,
            "The panel turns to face you. Off keeps it fixed to the pouch."),

        detail::toggle(Setting::MagazineEnabled, "MagazineCounter", detail::kMagazine, "Enabled", "Show magazine rounds", true,
            "A number above a magazine of DIAMOND's shows the rounds in it."),
        detail::choice(Setting::MagazineShowOn, "MagazineCounter", detail::kMagazine, "ShowOn", "Show on", kShowOn,
            static_cast<std::uint32_t>(ShowOn::Held),
            "Held: a magazine in your hand. HeldOrAimed: also a loose magazine your hand points at."),
        detail::choice(Setting::MagazineStyle, "MagazineCounter", detail::kMagazine, "Style", "Counter style", kCounterStyles,
            static_cast<std::uint32_t>(CounterStyle::Hud),
            "Plain: the rounds alone. Hud: the rounds over the magazine's capacity, like the game's counter. HudBracketed: Hud inside the game's brackets."),
        detail::toggle(Setting::MagazineCapacity, "MagazineCounter", detail::kMagazine, "ShowCapacity", "Show capacity", true,
            "With the Plain style: the magazine's capacity follows the rounds, as 17 /30. The Hud styles always show it."),
        detail::toggle(Setting::MagazineCaliber, "MagazineCounter", detail::kMagazine, "ShowCaliber", "Show caliber", true,
            "The name of the magazine's ammunition, such as 10mm, goes beside the number."),
        detail::choice(Setting::MagazineColor, "MagazineCounter", detail::kMagazine, "Color", "Counter colour", kCounterColors, 0,
            "The counter's colour."),
        detail::toggle(Setting::MagazineFillColors, "MagazineCounter", detail::kMagazine, "FillColors", "Low ammunition colours", true,
            "The counter turns amber when the magazine is low and red when it is empty."),
        detail::number(Setting::MagazineLowPercent, "MagazineCounter", detail::kMagazine, "LowAmmoPercent", "Low at", 25.0f, 0.0f, 100.0f, 5.0f,
            "With low ammunition colours: a magazine at or below this share of its capacity, in percent, counts as low."),
        detail::number(Setting::MagazineSize, "MagazineCounter", detail::kMagazine, "Size", "Counter size", 4.5f, 1.0f, 20.0f, 0.5f,
            "The counter's width, in game units."),
        detail::number(Setting::MagazineOpacity, "MagazineCounter", detail::kMagazine, "Opacity", "Counter opacity", 0.55f, 0.1f, 1.0f, 0.05f,
            "How opaque the counter is."),
        detail::number(Setting::MagazineHeight, "MagazineCounter", detail::kMagazine, "Height", "Counter height", 1.5f, 0.0f, 20.0f, 0.5f,
            "How far above the magazine the counter floats, in game units."),
        detail::toggle(Setting::MagazineHidePrompt, "MagazineCounter", detail::kMagazine, "HidePickupPrompt", "Hide the pickup prompt", true,
            "Hides the game's take prompt on a loose magazine your hand points at. Off keeps the game's prompt."),

        detail::toggle(Setting::WeaponChamberCartridge, "WeaponCounter", detail::kWeapon, "ChamberCartridge", "Chamber cartridge", true,
            "While DIAMOND reloads your weapon, ROCK's ammo counter shows the magazine's rounds with a cartridge for the round in the chamber. Off counts the chambered round with the magazine."),
        detail::toggle(Setting::WeaponNoMagazineLabel, "WeaponCounter", detail::kWeapon, "NoMagazineLabel", "Say when the magazine is out", true,
            "While the magazine is out of the weapon, the counter says NO MAG instead of the caliber."),
        detail::choice(Setting::WeaponReserve, "WeaponCounter", detail::kWeapon, "Reserve", "Reserve shows", kReserveUnits,
            static_cast<std::uint32_t>(ReserveUnit::Rounds),
            "The counter's reserve number: Rounds, your loose rounds; Magazines, the full magazines they fill."),
        detail::toggle(Setting::WeaponFillColors, "WeaponCounter", detail::kWeapon, "FillColors", "Low ammunition colours", true,
            "The counter turns amber when the magazine is low and red when it is empty."),
        detail::number(Setting::WeaponLowPercent, "WeaponCounter", detail::kWeapon, "LowAmmoPercent", "Low at", 25.0f, 0.0f, 100.0f, 5.0f,
            "With low ammunition colours: a magazine at or below this share of its capacity, in percent, counts as low."),
    };
    inline constexpr std::size_t kSettingCount = kSettings.size();
    constexpr const Metadata& metadata(Setting id) { return kSettings[static_cast<std::size_t>(id)]; }
    constexpr const Metadata* find(std::string_view table, std::string_view key) {
        for (const auto& setting : kSettings)
            if (table == setting.table && key == setting.key) return &setting;
        return nullptr;
    }

    // values[Setting] as Type describes; revision advances with every change.
    struct Snapshot {
        std::uint32_t size{ sizeof(Snapshot) };
        std::uint32_t count{};
        std::uint64_t revision{};
        std::array<float, 64> values{};
    };

    struct Api {
        std::uint32_t size{ sizeof(Api) };
        std::uint32_t major{ kMajor };
        std::uint32_t minor{ kMinor };
        std::uint32_t reserved{};
        // Any thread, no file access. The caller sets result->size.
        Status (*snapshot)(Snapshot* result) noexcept;
        // Any thread except DIAMOND's frame callback: writes DIAMOND.toml and
        // keeps the player's notes. The game applies it on its next frame. The
        // error buffer is optional and NUL-terminated.
        Status (*setValue)(Setting id, float value, char* error, std::uint32_t capacity) noexcept;
    };

    // Process-lifetime table for major 2 with minor >= minimumMinor and
    // tableSize >= sizeof(Api); null for anything else, never a fallback.
    using Query = const Api* (*)(std::uint32_t major, std::uint32_t minimumMinor, std::uint32_t tableSize) noexcept;

    static_assert(sizeof(Snapshot) == 272);
    static_assert(sizeof(Api) == 32);
    static_assert(kSettingCount <= std::tuple_size_v<decltype(Snapshot::values)>);
    static_assert([] {
        for (std::size_t i = 0; i < kSettings.size(); ++i)
            if (static_cast<std::size_t>(kSettings[i].id) != i) return false;
        return true;
    }(), "kSettings is in Setting order");
}
