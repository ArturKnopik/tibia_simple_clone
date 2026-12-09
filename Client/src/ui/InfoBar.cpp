#include "ui/InfoBar.h"

namespace g2d::ui {

namespace {

constexpr float WIDTH = 900.f;
constexpr float INFO_HEIGHT = 20.f;
constexpr float HELP_HEIGHT = 18.f;
constexpr unsigned HELP_TEXT_SIZE = 12;
const sf::Color HELP_COLOR(160, 160, 160);

} // namespace

InfoBar::InfoBar()
{
	setMouseTransparent(true);
	setSize({WIDTH, INFO_HEIGHT + HELP_HEIGHT + 6.f});
	setAnchor(gui::Anchor::TopLeft, {8.f, 4.f});
	m_info = &add<gui::Label>();
	m_info->setSize({WIDTH, INFO_HEIGHT});
	m_help = &add<gui::Label>();
	m_help->setPosition({0.f, INFO_HEIGHT});
	m_help->setSize({WIDTH, HELP_HEIGHT});
	m_help->setTextSize(HELP_TEXT_SIZE);
	m_help->setColor(HELP_COLOR);
}

} // namespace g2d::ui
