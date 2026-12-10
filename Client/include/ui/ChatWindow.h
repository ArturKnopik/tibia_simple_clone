#pragma once
#include "ClientWorld.h"
#include "Gui/Button.h"
#include "Gui/TextBox.h"
#include "Gui/TextLog.h"
#include "Gui/Window.h"

#include <cstdint>
#include <functional>
#include <string>

namespace g2d::ui {

// Chat history and the input line.
// Pinned: anchored to the bottom-left corner, cannot be dragged and always shows the history.
// Unpinned: can be dragged anywhere (it stays in its place until moved); it collapses to the input line when nobody
// typed and no message arrived for IDLE_HIDE_SECONDS, and expands again on a new message or when the input gets focus.
class ChatWindow : public gui::Window
{
public:
	static constexpr float WIDTH = 460.f;
	static constexpr float HEIGHT = 210.f;
	static constexpr float IDLE_HIDE_SECONDS = 8.f;

	ChatWindow();
	std::function<void(const std::string&)> onSend;
	std::function<void(bool pinned)> onPinChanged; // the pin button was clicked

	void focusInput() { m_input->focus(); }
	void sync(const ClientWorld& world); // copies chat lines the world received since the last call
	void setPinned(bool pinned);
	bool isPinned() const { return m_pinned; }
	bool isHistoryShown() const { return m_historyShown; }

	void onUpdate(float deltaSeconds) override;

private:
	void submit(gui::TextBox& box);
	void cancel(gui::TextBox& box);
	void togglePin();
	void showHistory(bool shown);

	gui::TextLog* m_log = nullptr;
	gui::TextBox* m_input = nullptr;
	gui::Button* m_pinButton = nullptr;
	const ClientWorld* m_world = nullptr;
	uint64_t m_serial = 0;
	bool m_pinned = true;
	bool m_historyShown = true;
	float m_idleSeconds = 0.f;
};

} // namespace g2d::ui
