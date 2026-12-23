#pragma once
#include <Geode/Geode.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/Toggler.hpp>
#include "Physics.hpp"

// The settings window that opens from the editor button.
class PhysicsPopup : public geode::Popup {
protected:
    EditorUI* m_editorUI = nullptr;
    std::vector<std::pair<geode::TextInput*, double*>> m_inputs;
    geode::TextInput* m_spawnGroupInput = nullptr;

    bool init(EditorUI* editorUI);
    void addPicker(char const* title, float y, std::vector<std::string> names, int* value);
    geode::TextInput* addInput(char const* title, cocos2d::CCPoint pos);
    void addNumber(char const* title, cocos2d::CCPoint pos, double* value);
    void readInputs();
    void onApply();

public:
    static PhysicsPopup* create(EditorUI* editorUI);
};

// Simulates the objects and creates the triggers. Returns a summary or an error.
geode::Result<std::string> applyPhysics(EditorUI* editorUI, phys::Settings settings);
