#pragma once
#include "ClientWorld.h"
#include "Gui/Label.h"
#include "Gui/ProgressBar.h"
#include "Gui/Window.h"

namespace g2d::ui {

// Health, mana and experience bars with the level.
class StatusWindow : public gui::Window
{
public:
	static constexpr float WIDTH = 240.f;
	static constexpr float HEIGHT = 122.f;

	StatusWindow();
	void update(const PlayerStats& stats);

private:
	gui::ProgressBar& addBar(sf::Color color, float y, float height);

	gui::ProgressBar* m_health = nullptr;
	gui::ProgressBar* m_mana = nullptr;
	gui::ProgressBar* m_experience = nullptr;
	gui::Label* m_level = nullptr;
	gui::Label* m_combat = nullptr; // attack, defense, armor, speed
};

} // namespace g2d::ui
