#include "ui/LoginScreen.h"

namespace g2d::ui {

namespace {

constexpr size_t MAX_FIELD = 128;
constexpr float FIELD_X = 16.f;
constexpr float FIELD_W = LoginForm::WIDTH - 2.f * FIELD_X;
const sf::Color TITLE_COLOR(230, 200, 120);
const sf::Color ERROR_COLOR(240, 120, 100);
const sf::Color HINT_COLOR(150, 150, 150);
const sf::Color SERVER_COLOR(120, 120, 120);

}  // namespace

// ------------------------------------------------------------------ LoginForm

LoginForm::LoginForm() : gui::Window("Login") {
    setDraggable(false);
    setSize({WIDTH, HEIGHT});
    loginBox_ = &addField("Login", 28.f);
    password_ = &addField("Password", 84.f);
    password_->setPassword(true);
    login_ = &add<gui::Button>("Log in", [this] {
        if (onSubmit) {
            onSubmit();
        }
    });
    login_->setPosition({FIELD_X, 146.f});
    login_->setSize({FIELD_W, 32.f});
    addHint();
}

gui::TextBox& LoginForm::addField(const char* label, float y) {
    auto& text = add<gui::Label>(label);
    text.setPosition({FIELD_X, y});
    text.setSize({FIELD_W, 18.f});
    auto& box = add<gui::TextBox>();
    box.setPosition({FIELD_X, y + 20.f});
    box.setSize({FIELD_W, 30.f});
    box.setMaxLength(MAX_FIELD);
    box.setTrimPaste(true);
    box.onSubmit = [this](gui::TextBox&) {
        if (onSubmit) {
            onSubmit();
        }
    };
    return box;
}

void LoginForm::addHint() {
    auto& hint = add<gui::Label>("Tab: next field   Ctrl+V: paste   Enter: log in   Esc: quit");
    hint.setPosition({FIELD_X, 190.f});
    hint.setSize({FIELD_W, 24.f});
    hint.setTextSize(12);
    hint.setColor(HINT_COLOR);
}

void LoginForm::setEditable(bool editable) {
    loginBox_->setEnabled(editable);
    password_->setEnabled(editable);
    login_->setEnabled(editable);
}

// ------------------------------------------------------------------ LoginScreen

LoginScreen::LoginScreen() {
    setFillParent(true);
    setMouseTransparent(true);
    addTitle();
    form_ = &add<LoginForm>();
    form_->setAnchor(gui::Anchor::Center, {0.f, 10.f});
    form_->onSubmit = [this] {
        if (onLogin) {
            onLogin();
        }
    };
    status_ = &addFooter(LoginForm::HEIGHT / 2.f + 40.f, 17, ERROR_COLOR);
    server_ = &add<gui::Label>("", gui::Align::Center);
    server_->setSize({400.f, 20.f});
    server_->setAnchor(gui::Anchor::Bottom, {0.f, -24.f});
    server_->setColor(SERVER_COLOR);
}

void LoginScreen::addTitle() {
    auto& title = add<gui::Label>("Game2D", gui::Align::Center);
    title.setSize({400.f, 60.f});
    title.setAnchor(gui::Anchor::Top, {0.f, 90.f});
    title.setTextSize(48);
    title.setColor(TITLE_COLOR);
}

gui::Label& LoginScreen::addFooter(float offsetY, unsigned textSize, sf::Color color) {
    auto& label = add<gui::Label>("", gui::Align::Center);
    label.setSize({700.f, 24.f});
    label.setAnchor(gui::Anchor::Center, {0.f, offsetY});
    label.setTextSize(textSize);
    label.setColor(color);
    return label;
}

void LoginScreen::setCredentials(const std::string& login, const std::string& password) {
    form_->loginBox().setText(login);
    form_->password().setText(password);
}

void LoginScreen::focusInput() {
    if (form_->loginBox().text().empty()) {
        form_->loginBox().focus();
    } else {
        form_->password().focus();
    }
}

}  // namespace g2d::ui
