#pragma once
#include "Gui/Label.h"
#include "Gui/Widget.h"

#include <string>

namespace g2d::ui {

// Two text lines in the top-left corner (status line and key help).
class InfoBar : public gui::Widget
{
public:
	InfoBar();
	void setInfo(const std::string& text) { m_info->setText(text); }
	void setHelp(const std::string& text) { m_help->setText(text); }

private:
	gui::Label* m_info = nullptr;
	gui::Label* m_help = nullptr;
};

} // namespace g2d::ui
