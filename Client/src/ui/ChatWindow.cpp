#include "ui/ChatWindow.h"

#include "Gui/Gui.h"
#include "ui/UiLayout.h"

#include <algorithm>

namespace g2d::ui {

namespace {

constexpr size_t MAX_CHAT_LENGTH = 200;
constexpr float INPUT_HEIGHT = 26.f;
constexpr float PIN_BUTTON_WIDTH = 56.f;
constexpr float COLLAPSED_HEIGHT = CONTENT_TOP + INPUT_HEIGHT + CONTENT_PADDING;
const sf::Vector2f PINNED_OFFSET{SCREEN_MARGIN, -SCREEN_MARGIN};

sf::Color chatColor(MessageType type)
{
	switch (type) {
		case MessageType::Event:
			return {255, 255, 255};
		case MessageType::Warning:
			return {255, 120, 100};
		case MessageType::Look:
			return {150, 220, 150};
		case MessageType::Speech:
			return {255, 240, 120};
		case MessageType::Status:
			break;
	}
	return {200, 200, 200};
}

} // namespace

ChatWindow::ChatWindow() : gui::Window("Chat")
{
	setSize({WIDTH, HEIGHT});
	m_log = &add<gui::TextLog>();
	m_log->setPosition({CONTENT_PADDING, CONTENT_TOP});
	m_log->setSize({WIDTH - 2.f * CONTENT_PADDING, HEIGHT - CONTENT_TOP - INPUT_HEIGHT - 2.f * CONTENT_PADDING});
	m_input = &add<gui::TextBox>();
	m_input->setSize({WIDTH - 2.f * CONTENT_PADDING, INPUT_HEIGHT});
	m_input->setMaxLength(MAX_CHAT_LENGTH);
	m_input->setPlaceholder("Press Enter to chat");
	m_input->onSubmit = [this](gui::TextBox& box) { submit(box); };
	m_input->onEscape = [this](gui::TextBox& box) { cancel(box); };
	m_pinButton = &add<gui::Button>("", [this] { togglePin(); });
	m_pinButton->setPosition({WIDTH - PIN_BUTTON_WIDTH - 2.f, 2.f});
	m_pinButton->setSize({PIN_BUTTON_WIDTH, TITLE_HEIGHT - 4.f});
	showHistory(true);
	m_pinned = false; // force setPinned to apply the anchor
	setPinned(true);
}

void ChatWindow::submit(gui::TextBox& box)
{
	const std::string text = box.text();
	cancel(box);
	if (!text.empty() && onSend) {
		onSend(text);
	}
}

void ChatWindow::cancel(gui::TextBox& box)
{
	box.clear();
	if (gui()) {
		gui()->setFocus(nullptr);
	}
}

void ChatWindow::togglePin()
{
	setPinned(!m_pinned);
	if (onPinChanged) {
		onPinChanged(m_pinned);
	}
}

void ChatWindow::setPinned(bool pinned)
{
	if (pinned == m_pinned) {
		return;
	}
	m_pinned = pinned;
	setDraggable(!pinned);
	m_pinButton->setText(pinned ? "Unpin" : "Pin");
	m_idleSeconds = 0.f;
	if (pinned) {
		showHistory(true);
		setAnchor(gui::Anchor::BottomLeft, PINNED_OFFSET);
	} // unpinned: stays anchored where it is until the player drags it away
}

// Collapsing keeps the bottom edge (the input line) in place.
void ChatWindow::showHistory(bool shown)
{
	const float oldHeight = size().y;
	const float newHeight = shown ? HEIGHT : COLLAPSED_HEIGHT;
	m_historyShown = shown;
	m_log->setVisible(shown);
	m_input->setPosition({CONTENT_PADDING, newHeight - INPUT_HEIGHT - CONTENT_PADDING});
	setSize({WIDTH, newHeight});
	if (!isAnchored() && oldHeight != newHeight) {
		setPosition(position() + sf::Vector2f(0.f, oldHeight - newHeight));
	}
}

void ChatWindow::onUpdate(float deltaSeconds)
{
	if (m_pinned) {
		return;
	}
	m_idleSeconds = m_input->hasFocus() ? 0.f : m_idleSeconds + deltaSeconds;
	const bool active = m_idleSeconds < IDLE_HIDE_SECONDS;
	if (active != m_historyShown) {
		showHistory(active);
	}
}

void ChatWindow::sync(const ClientWorld& world)
{
	if (m_world != &world) { // a new login creates a new world with its own line counter
		m_world = &world;
		m_serial = 0;
	}
	const auto& chat = world.chat;
	const size_t fresh = size_t(std::min<uint64_t>(world.chatSerial - m_serial, chat.size()));
	for (size_t i = chat.size() - fresh; i < chat.size(); ++i) {
		m_log->addLine(chat[i].text, chatColor(chat[i].type));
	}
	if (fresh > 0) {
		m_idleSeconds = 0.f; // a new message shows the history again
	}
	m_serial = world.chatSerial;
}

} // namespace g2d::ui
