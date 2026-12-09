#include "InputBindings.h"

#include <array>
#include <utility>

namespace g2d {

namespace {

using Key = sf::Keyboard::Key;

constexpr std::array KEY_BINDINGS = {
    std::pair{Key::Enter, InputAction::FocusChat},     std::pair{Key::F10, InputAction::ToggleSettings},
    std::pair{Key::I, InputAction::ToggleInventory},   std::pair{Key::E, InputAction::UseInFront},
    std::pair{Key::Space, InputAction::TargetNearest}, std::pair{Key::Escape, InputAction::Cancel},
    std::pair{Key::F2, InputAction::DebugStackView},   std::pair{Key::F3, InputAction::DebugCollision},
    std::pair{Key::Equal, InputAction::DebugZoomIn},   std::pair{Key::Add, InputAction::DebugZoomIn},
    std::pair{Key::Hyphen, InputAction::DebugZoomOut}, std::pair{Key::Subtract, InputAction::DebugZoomOut},
    std::pair{Key::F11, InputAction::DebugFullscreen},
};

struct WalkBinding
{
	Key primary;
	Key alternative;
	Direction direction;
};

constexpr std::array WALK_BINDINGS = {
    WalkBinding{Key::Up, Key::W, Direction::North},
    WalkBinding{Key::Down, Key::S, Direction::South},
    WalkBinding{Key::Left, Key::A, Direction::West},
    WalkBinding{Key::Right, Key::D, Direction::East},
};

} // namespace

InputAction actionForKey(sf::Keyboard::Key key)
{
	for (const auto& [boundKey, action] : KEY_BINDINGS) {
		if (boundKey == key) {
			return action;
		}
	}
	return InputAction::None;
}

InputAction actionForMouseButton(sf::Mouse::Button button)
{
	switch (button) {
		case sf::Mouse::Button::Right:
			return InputAction::UseOrAttack;
		case sf::Mouse::Button::Left:
			return InputAction::DragItem;
		default:
			return InputAction::None;
	}
}

bool isDebugAction(InputAction action)
{
	switch (action) {
		case InputAction::DebugStackView:
		case InputAction::DebugCollision:
		case InputAction::DebugZoomIn:
		case InputAction::DebugZoomOut:
		case InputAction::DebugFullscreen:
			return true;
		default:
			return false;
	}
}

std::optional<Direction> pressedWalkDirection()
{
	for (const WalkBinding& binding : WALK_BINDINGS) {
		if (sf::Keyboard::isKeyPressed(binding.primary) || sf::Keyboard::isKeyPressed(binding.alternative)) {
			return binding.direction;
		}
	}
	return std::nullopt;
}

bool isTurnModifierPressed()
{
	return sf::Keyboard::isKeyPressed(Key::LControl) || sf::Keyboard::isKeyPressed(Key::RControl);
}

} // namespace g2d
