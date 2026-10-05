#pragma once
#include <array>
#include <string_view>

namespace diamond::configuration {
    inline constexpr char kReloadExport[]="DIAMONDAPI_ReloadSettingsV1";
    // PALM calls this on its F4SE task thread after saving the INI. Validated
    // values are queued for the animation frame owner; false means rejection.
    using ReloadSettings=bool(*)() noexcept;
    struct Setting {
        const char* section;const char* key;const char* label;const char* defaultValue;
        bool boolean;double minimum,maximum,step;
    };
    inline constexpr std::array kSettings{
        Setting{"Pouch","bEnabled","Show ammo pouch","true",true,0,1,1},
        Setting{"Pouch","fUpGame","Height","6.7656",false,-80,80,.1},
        Setting{"Pouch","fForwardGame","Forward / back","9.8",false,-80,80,.1},
        Setting{"Pouch","fLeftGame","Left / right","7.8844",false,-80,80,.1},
        Setting{"Pouch","fRotationXDegrees","Rotate X","0.0",false,-180,180,1},
        Setting{"Pouch","fRotationYDegrees","Rotate Y","0.0",false,-180,180,1},
        Setting{"Pouch","fRotationZDegrees","Rotate Z","0.0",false,-180,180,1},
        Setting{"Pouch","fScale","Pouch size","0.8",false,.1,3,.05},
        Setting{"GrabArea","fCenterX","Pickup center X","0.0",false,-30,30,.1},
        Setting{"GrabArea","fCenterY","Pickup center Y","4.0",false,-30,30,.1},
        Setting{"GrabArea","fCenterZ","Pickup center Z","3.0",false,-30,30,.1},
        Setting{"GrabArea","fHalfWidth","Pickup half width","4.0",false,1,30,.1},
        Setting{"GrabArea","fHalfHeight","Pickup half height","3.0",false,1,30,.1},
        Setting{"GrabArea","fHalfDepth","Pickup half depth","3.0",false,1,30,.1},
        Setting{"Feedback","bHaptics","Pouch hover vibration","true",true,0,1,1},
        Setting{"Feedback","fHapticIntensity","Vibration strength","0.35",false,0,1,.01},
        Setting{"Feedback","fHapticIntervalSeconds","Vibration interval","0.12",false,.05,1,.01},
        Setting{"Feedback","bShowGrabZone","Show grab zone boundary","true",true,0,1,1},
        Setting{"AmmoHUD","fOffsetRightGame","HUD right / left","0.0",false,-30,30,.1},
        Setting{"AmmoHUD","fOffsetUpGame","HUD up / down","0.0",false,-30,30,.1},
        Setting{"AmmoHUD","fOffsetOutwardGame","HUD outward from palm","6.0",false,-30,30,.1},
        Setting{"PouchUI","fIndicatorRightGame","Indicator right / left","0.0",false,-50,50,.1},
        Setting{"PouchUI","fIndicatorUpGame","Indicator up / down","0.0",false,-50,50,.1},
        Setting{"PouchUI","fIndicatorOutwardGame","Indicator outward","8.0",false,-50,50,.1},
        Setting{"PouchUI","fIndicatorTiltDegrees","Indicator tilt","0.0",false,-180,180,1},
        Setting{"PouchUI","fIndicatorTurnDegrees","Indicator turn","0.0",false,-180,180,1},
        Setting{"PouchUI","fIndicatorRollDegrees","Indicator roll","0.0",false,-180,180,1},
        Setting{"PouchUI","bIndicatorFacePlayer","Indicator faces you","true",true,0,1,1}
    };
    constexpr const Setting* find(std::string_view key) noexcept {
        for(const auto& setting:kSettings)if(key==setting.key)return &setting;return nullptr;
    }
}
