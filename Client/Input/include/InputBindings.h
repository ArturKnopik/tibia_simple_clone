#pragma once
// One place that maps keys and mouse buttons to game actions.
#include "Core/Position.h"

#include <SFML/Window/Keyboard.hpp>
#include <SFML/Window/Mouse.hpp>
#include <optional>

namespace g2d {

enum class InputAction
{
	None,
	// keyboard
	FocusChat,       // Enter
	ToggleSettings,  // F10
	ToggleInventory, // I
	UseInFront,      // E
	TargetNearest,   // Space
	Cancel,          // Esc: close settings, stop attacking, log out
	DebugStackView,  // F2 (debug mode)
	DebugCollision,  // F3 (debug mode)
	DebugZoomIn,     // + (debug mode)
	DebugZoomOut,    // - (debug mode)
	DebugFullscreen, // F11 (debug mode)
	// mouse
	UseOrAttack, // right button: attack the creature, otherwise use the tile / inventory item
	DragItem,    // left button: drag an item (world <-> inventory, inside the inventory)
};

InputAction actionForKey(sf::Keyboard::Key key);
InputAction actionForMouseButton(sf::Mouse::Button button);
bool isDebugAction(InputAction action);

// Walking: arrows or WASD; with Ctrl held the player only turns.
std::optional<Direction> pressedWalkDirection();
bool isTurnModifierPressed();

} // namespace g2d
