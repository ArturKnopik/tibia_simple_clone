#include "ui/StatusWindow.h"

#include "ui/UiLayout.h"

#include <algorithm>
#include <format>

namespace g2d::ui {

namespace {

const sf::Color HEALTH_COLOR(190, 30, 30);
const sf::Color EXPERIENCE_COLOR(60, 130, 240);
constexpr float BAR_MARGIN = 10.f;

} // namespace

StatusWindow::StatusWindow() : gui::Window("Status")
{
	setSize({WIDTH, HEIGHT});
	setDraggable(false); // docked in the side panel
	setAnchor(gui::Anchor::TopRight, {-SCREEN_MARGIN, SCREEN_MARGIN});
	m_health = &addBar(HEALTH_COLOR, CONTENT_TOP + 2.f, 18.f);
	m_experience = &addBar(EXPERIENCE_COLOR, CONTENT_TOP + 26.f, 10.f);
	m_level = &add<gui::Label>("", gui::Align::Center);
	m_level->setPosition({BAR_MARGIN, CONTENT_TOP + 42.f});
	m_level->setSize({WIDTH - 2.f * BAR_MARGIN, 24.f});
	m_combat = &add<gui::Label>("", gui::Align::Center);
	m_combat->setPosition({BAR_MARGIN, CONTENT_TOP + 64.f});
	m_combat->setSize({WIDTH - 2.f * BAR_MARGIN, 24.f});
}

gui::ProgressBar& StatusWindow::addBar(sf::Color color, float y, float height)
{
	auto& bar = add<gui::ProgressBar>(color);
	bar.setPosition({BAR_MARGIN, y});
	bar.setSize({WIDTH - 2.f * BAR_MARGIN, height});
	return bar;
}

void StatusWindow::update(const PlayerStats& stats)
{
	if (stats.maxHealth == 0) {
		return;
	}
	m_health->setValue(float(stats.health) / float(stats.maxHealth));
	m_health->setText(std::format("HP {} / {}", stats.health, stats.maxHealth));
	const uint64_t span = stats.nextLevel > stats.levelStart ? stats.nextLevel - stats.levelStart : 1;
	m_experience->setValue(float(stats.experience - std::min(stats.experience, stats.levelStart)) / float(span));
	m_level->setText(std::format("Level {}   Exp {} / {}", stats.level, stats.experience, stats.nextLevel));
	m_combat->setText(
	    std::format("Atk {}  Def {}%  Arm {}  Spd {:+}%", stats.attack, stats.defense, stats.armor, stats.speed));
}

} // namespace g2d::ui
