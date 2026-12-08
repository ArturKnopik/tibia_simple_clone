#include "ui/Hud.h"

namespace g2d::ui {

Hud::Hud() {
    setFillParent(true);
    setMouseTransparent(true);
    info_ = &add<InfoBar>();
    chat_ = &add<ChatWindow>();
    panel_ = &add<SidePanel>();
    status_ = &panel_->add<StatusWindow>();
    menu_ = &panel_->add<MenuWindow>();
    settings_ = &add<SettingsWindow>();  // last: drawn above the other windows
}

}  // namespace g2d::ui
