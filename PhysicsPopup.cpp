#include "PhysicsPopup.hpp"

using namespace geode::prelude;

// Remembered until the game closes, so the window reopens as you left it.
static phys::Settings s_settings;

PhysicsPopup* PhysicsPopup::create(EditorUI* editorUI) {
    auto ret = new PhysicsPopup();
    if (ret->init(editorUI)) {
        ret->autorelease();
        return ret;
    }
    delete ret;
    return nullptr;
}

bool PhysicsPopup::init(EditorUI* editorUI) {
    if (!Popup::init(400.f, 285.f)) return false;
    m_editorUI = editorUI;
    this->setTitle("Object Physics");

    static_assert(sizeof(int) == sizeof(phys::Start), "enums are stored as int");
    this->addPicker("Starts when", 236.f,
        { "Player gets near", "Level starts", "Player jumps on it", "Player touches it", "Group is spawned" },
        reinterpret_cast<int*>(&s_settings.start));
    this->addPicker("Falls towards", 210.f, { "Down", "Up", "Left", "Right" },
        reinterpret_cast<int*>(&s_settings.direction));
    this->addPicker("When stood on", 184.f,
        { "Nothing special", "Sinks, springs back", "Small bounce", "Medium bounce", "Big bounce" },
        reinterpret_cast<int*>(&s_settings.effect));

    float const x0 = 55.f, dx = 72.5f, y0 = 142.f, y1 = 98.f;
    this->addNumber("Gravity", { x0, y0 }, &s_settings.gravity);
    this->addNumber("Bounce %", { x0 + dx, y0 }, &s_settings.bounce);
    this->addNumber("Friction %", { x0 + dx * 2, y0 }, &s_settings.friction);
    this->addNumber("Speed X", { x0 + dx * 3, y0 }, &s_settings.velX);
    this->addNumber("Speed Y", { x0 + dx * 4, y0 }, &s_settings.velY);
    this->addNumber("Delay", { x0, y1 }, &s_settings.delay);
    this->addNumber("Max time", { x0 + dx, y1 }, &s_settings.maxTime);
    this->addNumber("Return after", { x0 + dx * 2, y1 }, &s_settings.returnAfter);
    this->addNumber("Near dist.", { x0 + dx * 3, y1 }, &s_settings.lead);
    m_spawnGroupInput = this->addInput("Spawn group", { x0 + dx * 4, y1 });
    m_spawnGroupInput->setCommonFilter(CommonFilter::Uint);
    m_spawnGroupInput->setMaxCharCount(4);
    m_spawnGroupInput->setString(numToString(s_settings.spawnGroup));

    auto toggle = Toggler::createWithStandardSprites(0.6f, [](Toggler*, bool on) {
        s_settings.separate = on;
    });
    toggle->setToggled(s_settings.separate);
    m_mainLayer->addChildAtPosition(toggle, Anchor::BottomLeft, { 32.f, 32.f });
    auto toggleLabel = CCLabelBMFont::create("Each object\nseparately", "bigFont.fnt");
    toggleLabel->setScale(0.3f);
    toggleLabel->setAnchorPoint({ 0.f, 0.5f });
    m_mainLayer->addChildAtPosition(toggleLabel, Anchor::BottomLeft, { 48.f, 32.f });

    auto apply = Button::createWithNode(ButtonSprite::create("Add physics"), [this](Button*) { this->onApply(); });
    m_mainLayer->addChildAtPosition(apply, Anchor::Bottom, { 0.f, 32.f });

    auto info = Button::createWithSpriteFrameName("GJ_infoIcon_001.png", [](Button*) {
        FLAlertLayer::create(nullptr, "Object Physics",
            "<cy>Gravity</c> is in blocks per second squared, <cy>speeds</c> in blocks per second, "
            "<cy>times</c> in seconds.\n"
            "<cg>Return after</c>: 0 means it stays where it lands.\n"
            "<cg>Near dist.</c>: blocks before the object, for <cl>Player gets near</c>.\n"
            "<cg>Spawn group</c>: only for <cl>Group is spawned</c>.\n"
            "The motion is <co>worked out now</c>. If you move things later, undo and add it again.",
            "OK", nullptr, 380.f)->show();
    });
    m_mainLayer->addChildAtPosition(info, Anchor::BottomRight, { -28.f, 32.f });
    return true;
}

void PhysicsPopup::addPicker(char const* title, float y, std::vector<std::string> names, int* value) {
    auto label = CCLabelBMFont::create(title, "goldFont.fnt");
    label->setScale(0.5f);
    label->setAnchorPoint({ 0.f, 0.5f });
    label->setPosition({ 22.f, y });
    m_mainLayer->addChild(label);

    auto text = CCLabelBMFont::create(names[*value].c_str(), "bigFont.fnt");
    text->setPosition({ 262.f, y });
    text->limitLabelWidth(180.f, 0.45f, 0.1f);
    m_mainLayer->addChild(text);

    for (int step : { -1, 1 }) {
        auto arrow = CCSprite::createWithSpriteFrameName("GJ_arrow_03_001.png");
        arrow->setFlipX(step > 0);
        arrow->setScale(0.6f);
        auto button = Button::createWithNode(arrow, [names, value, text, step](Button*) {
            int const count = static_cast<int>(names.size());
            *value = (*value + step + count) % count;
            text->setString(names[*value].c_str());
            text->limitLabelWidth(180.f, 0.45f, 0.1f);
        });
        button->setPosition({ 262.f + step * 108.f, y });
        m_mainLayer->addChild(button);
    }
}

TextInput* PhysicsPopup::addInput(char const* title, CCPoint pos) {
    auto input = TextInput::create(64.f, "0");
    input->setScale(0.95f);
    input->setPosition(pos);
    m_mainLayer->addChild(input);

    auto label = CCLabelBMFont::create(title, "goldFont.fnt");
    label->limitLabelWidth(66.f, 0.42f, 0.1f);
    label->setPosition({ pos.x, pos.y + 22.f });
    m_mainLayer->addChild(label);
    return input;
}

void PhysicsPopup::addNumber(char const* title, CCPoint pos, double* value) {
    auto input = this->addInput(title, pos);
    input->setCommonFilter(CommonFilter::Float);
    input->setMaxCharCount(7);
    input->setString(numToString(*value));
    m_inputs.emplace_back(input, value);
}

void PhysicsPopup::readInputs() {
    for (auto const& [input, value] : m_inputs) {
        // Empty or half-typed numbers count as 0.
        *value = numFromString<double>(input->getString()).unwrapOr(0.0);
    }
    s_settings.spawnGroup = numFromString<int>(m_spawnGroupInput->getString()).unwrapOr(0);
    s_settings.sanitize();
}

void PhysicsPopup::onApply() {
    this->readInputs();
    auto result = applyPhysics(m_editorUI, s_settings);
    if (result.isErr()) {
        FLAlertLayer::create("Object Physics", result.unwrapErr(), "OK")->show();
        return;
    }
    Notification::create(result.unwrap(), NotificationIcon::Success, 3.f)->show();
    this->onClose(nullptr);
}
