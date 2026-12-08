#include "ui/Hud.h"

namespace g2d::ui {

Hud::Hud() {
    setFillParent(true);
    setMouseTransparent(true);
    info_ = &add<InfoBar>();
    status_ = &add<StatusWindow>();
    chat_ = &add<ChatWindow>();
    menu_ = &add<MenuWindow>();
    settings_ = &add<SettingsWindow>();  // last: drawn above the other windows
}

}  // namespace g2d::ui
