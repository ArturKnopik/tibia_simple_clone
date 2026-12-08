#pragma once
#include <functional>
#include <string>

#include "Gui/Widgets.h"

namespace g2d::ui {

// The "Login" window: login and password fields and the login button.
class LoginForm : public gui::Window {
public:
    static constexpr float WIDTH = 380.f;
    static constexpr float HEIGHT = 226.f;

    LoginForm();
    std::function<void()> onSubmit;  // Enter in a field or the button
    gui::TextBox& loginBox() { return *loginBox_; }
    gui::TextBox& password() { return *password_; }
    void setEditable(bool editable);

private:
    gui::TextBox& addField(const char* label, float y);
    void addHint();

    gui::TextBox* loginBox_ = nullptr;
    gui::TextBox* password_ = nullptr;
    gui::Button* login_ = nullptr;
};

// Whole login screen: title, the login form, status message and server address.
class LoginScreen : public gui::Widget {
public:
    LoginScreen();
    std::function<void()> onLogin;
    void setCredentials(const std::string& login, const std::string& password);
    std::string loginName() const { return form_->loginBox().text(); }
    std::string password() const { return form_->password().text(); }
    void setStatus(const std::string& text) { status_->setText(text); }
    void setServer(const std::string& text) { server_->setText(text); }
    void setEditable(bool editable) { form_->setEditable(editable); }
    void focusInput();  // the first empty field

private:
    void addTitle();
    gui::Label& addFooter(float offsetY, unsigned textSize, sf::Color color);

    LoginForm* form_ = nullptr;
    gui::Label* status_ = nullptr;
    gui::Label* server_ = nullptr;
};

}  // namespace g2d::ui
