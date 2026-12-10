#include "ui/LoginForm.h"

namespace g2d::ui {

namespace {

constexpr size_t MAX_FIELD = 128;
constexpr float FIELD_X = 16.f;
constexpr float FIELD_WIDTH = LoginForm::WIDTH - 2.f * FIELD_X;
const sf::Color HINT_COLOR(150, 150, 150);

} // namespace

LoginForm::LoginForm() : gui::Window("Login")
{
	setDraggable(false);
	setSize({WIDTH, HEIGHT});
	m_loginBox = &addField("Login", 28.f);
	m_password = &addField("Password", 84.f);
	m_password->setPassword(true);
	m_login = &add<gui::Button>("Log in", [this] {
		if (onSubmit) {
			onSubmit();
		}
	});
	m_login->setPosition({FIELD_X, 146.f});
	m_login->setSize({FIELD_WIDTH, 32.f});
	addHint();
}

gui::TextBox& LoginForm::addField(const char* label, float y)
{
	auto& text = add<gui::Label>(label);
	text.setPosition({FIELD_X, y});
	text.setSize({FIELD_WIDTH, 18.f});
	auto& box = add<gui::TextBox>();
	box.setPosition({FIELD_X, y + 20.f});
	box.setSize({FIELD_WIDTH, 30.f});
	box.setMaxLength(MAX_FIELD);
	box.setTrimPaste(true);
	box.onSubmit = [this](gui::TextBox&) {
		if (onSubmit) {
			onSubmit();
		}
	};
	return box;
}

void LoginForm::addHint()
{
	auto& hint = add<gui::Label>("Tab: next field   Ctrl+V: paste   Enter: log in   Esc: quit");
	hint.setPosition({FIELD_X, 190.f});
	hint.setSize({FIELD_WIDTH, 24.f});
	hint.setTextSize(12);
	hint.setColor(HINT_COLOR);
}

void LoginForm::setEditable(bool editable)
{
	m_loginBox->setEnabled(editable);
	m_password->setEnabled(editable);
	m_login->setEnabled(editable);
}

} // namespace g2d::ui
