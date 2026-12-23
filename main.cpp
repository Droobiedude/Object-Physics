#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/Button.hpp>
#include <unordered_set>
#include "PhysicsPopup.hpp"

using namespace geode::prelude;

static bool isSolid(GameObject* obj) {
    switch (obj->m_objectType) {
        case GameObjectType::Solid:
        case GameObjectType::Slope:
        case GameObjectType::Breakable:
            return !obj->m_isNoTouch;
        default:
            return false;
    }
}

// Editor positions are shifted compared to the positions in level data (that is
// where the ground sits at y = 0). Read the shift from an object's own save data.
static CCPoint findOffset(GameObject* obj, LevelEditorLayer* layer) {
    CCPoint saved = obj->getPosition() - ccp(0.f, 90.f);
    std::string const data = obj->getSaveString(layer);
    auto const parts = utils::string::split(data, ",");
    for (size_t i = 0; i + 1 < parts.size(); i += 2) {
        if (parts[i] == "2") saved.x = numFromString<float>(parts[i + 1]).unwrapOr(saved.x);
        else if (parts[i] == "3") saved.y = numFromString<float>(parts[i + 1]).unwrapOr(saved.y);
    }
    return obj->getPosition() - saved;
}

static phys::Rect rectOf(GameObject* obj, CCPoint offset) {
    CCRect r = obj->getObjectRect();
    if (r.size.width < 1.f || r.size.height < 1.f) {
        // Decoration has no hitbox: treat it as one block.
        auto const pos = obj->getPosition();
        r = CCRect(pos.x - 15.f, pos.y - 15.f, 30.f, 30.f);
    }
    return {
        r.getMinX() - offset.x, r.getMinY() - offset.y,
        r.getMaxX() - offset.x, r.getMaxY() - offset.y
    };
}

struct Body {
    std::vector<GameObject*> objects;
    phys::Rect rect;
    phys::Motion motion;
    phys::BodyGroups groups;
};

Result<std::string> applyPhysics(EditorUI* ui, phys::Settings settings) {
    constexpr size_t MAX_BODIES = 50;
    auto layer = ui->m_editorLayer;

    // 1. Turn the selection into bodies.
    std::unordered_set<GameObject*> selected;
    std::vector<Body> bodies;
    CCPoint offset;
    for (auto obj : CCArrayExt<GameObject*>(ui->getSelectedObjects())) {
        if (obj->m_isTrigger) continue;
        if (obj->m_groupCount >= 10) {
            return Err("One of the selected objects already has <cy>10 groups</c>, so it can't get another one.");
        }
        if (selected.empty()) offset = findOffset(obj, layer);
        selected.insert(obj);
        auto const rect = rectOf(obj, offset);
        if (settings.separate || bodies.empty()) {
            bodies.push_back({ { obj }, rect, {}, {} });
        }
        else {
            bodies[0].objects.push_back(obj);
            bodies[0].rect.merge(rect);
        }
    }
    if (bodies.empty()) return Err("Select some <cy>objects</c> first (triggers don't count).");
    if (bodies.size() > MAX_BODIES) {
        return Err("That is {} separate objects, the limit is {}.\nSelect fewer, or turn off <cy>Each object separately</c>.", bodies.size(), MAX_BODIES);
    }
    if (settings.start == phys::Start::Spawned && (settings.spawnGroup < 1 || settings.spawnGroup > 9999)) {
        return Err("Type a <cy>Spawn group</c> from 1 to 9999.");
    }

    // 2. Everything solid that isn't selected can be landed on.
    phys::World world;
    for (auto obj : CCArrayExt<GameObject*>(layer->m_objects)) {
        if (isSolid(obj) && !selected.contains(obj)) world.add(rectOf(obj, offset));
    }

    // 3. Simulate, starting with the objects that land first, so that the
    //    others can come to rest on top of them.
    auto const dir = settings.direction;
    std::stable_sort(bodies.begin(), bodies.end(), [dir](Body const& a, Body const& b) {
        switch (dir) {
            case phys::Direction::Up: return a.rect.maxY > b.rect.maxY;
            case phys::Direction::Left: return a.rect.minX < b.rect.minX;
            case phys::Direction::Right: return a.rect.maxX > b.rect.maxX;
            default: return a.rect.minY < b.rect.minY;
        }
    });
    size_t moving = 0, unsettled = 0;
    for (auto& body : bodies) {
        body.motion = phys::simulate(body.rect, world, settings);
        world.add(body.rect.moved({ double(body.motion.totalX), double(body.motion.totalY) }));
        if (!body.motion.segments.empty()) moving++;
        if (!body.motion.settled) unsettled++;
    }
    if (!moving && settings.effect == phys::PlayerEffect::None) {
        return Err("Nothing would move: the objects are already <cy>resting</c> on something.\nLift them up, give them a speed, or pick another direction.");
    }

    // 4. Reserve group IDs and collision block IDs before changing anything.
    std::unordered_set<int> usedGroups { settings.spawnGroup }, usedBlocks;
    bool outOfIDs = false;
    auto newGroup = [&] {
        int const id = layer->getNextFreeGroupID(usedGroups);
        if (id < 1 || id > 9999 || !usedGroups.insert(id).second) outOfIDs = true;
        return id;
    };
    auto newBlock = [&] {
        int const id = layer->getNextFreeBlockID(usedBlocks);
        if (id < 1 || id > 9999 || !usedBlocks.insert(id).second) outOfIDs = true;
        return id;
    };
    bool const sensor = settings.start == phys::Start::JumpedOn || settings.start == phys::Start::Touched;
    for (auto& body : bodies) {
        bool const moves = !body.motion.segments.empty();
        if (!moves && settings.effect == phys::PlayerEffect::None) continue;
        auto& g = body.groups;
        g.body = newGroup();
        if (moves) {
            g.chain = newGroup();
            for (size_t i = 0; i < body.motion.segments.size(); i++) g.segments.push_back(newGroup());
            if (settings.returnAfter > 0) g.back = newGroup();
            if (sensor) { g.sensor = newGroup(); g.sensorBlock = newBlock(); }
        }
        if (settings.effect == phys::PlayerEffect::Sink) {
            g.sinkIn = newGroup();
            g.sinkOut = newGroup();
            g.sinkBlock = newBlock();
        }
        if (outOfIDs) return Err("This level has run out of free <cy>group</c> or <cy>block IDs</c>.");
    }

    // 5. Find empty space for the triggers, above everything nearby.
    double minX = 1e9, maxX = -1e9;
    for (auto const& body : bodies) {
        minX = std::min(minX, body.rect.minX - (settings.lead + 1) * phys::BLOCK);
        maxX = std::max(maxX, body.rect.minX + (body.motion.segments.size() + 4) * phys::BLOCK);
    }
    double top = 300;
    for (auto obj : CCArrayExt<GameObject*>(layer->m_objects)) {
        double const x = obj->getPositionX() - offset.x;
        if (x < 30 || (x >= minX && x <= maxX)) top = std::max<double>(top, obj->getPositionY() - offset.y);
    }
    double row = (std::floor(top / 30) + 3) * 30 + 15;

    // 6. Write the triggers.
    phys::TriggerWriter writer(std::max<int>(0, layer->m_currentLayer));
    for (auto const& body : bodies) {
        if (!body.groups.body) continue;
        phys::writeTriggers(writer, body.rect, body.motion, settings, body.groups, row);
        row += phys::ROW_HEIGHT;
    }

    // 7. Put the objects in their groups, then create the triggers.
    for (auto const& body : bodies) {
        int const id = body.groups.body;
        if (!id) continue;
        for (auto obj : body.objects) {
            obj->addToGroup(id);
            // The editor's playtest uses its own list of group members.
            auto members = layer->getGroup(id);
            if (!members || !members->containsObject(obj)) layer->addToGroup(obj, id, false);
        }
    }
    auto created = ui->pasteObjects(writer.str(), false, false);
    ui->updateButtons();
    if (!created || created->count() == 0) {
        return Err("The game refused to create the triggers. The level may be at its <cy>object limit</c>.");
    }

    auto text = fmt::format("Added {} triggers for {} object{}", writer.count(), selected.size(), selected.size() == 1 ? "" : "s");
    if (unsettled) text += fmt::format("\n{} still moving at max time", unsettled);
    return Ok(text);
}

class $modify(PhysicsEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        // The button gets its own menu instead of a place in the Edit tab. In
        // 2.209 the Edit tab has two layouts (normal and D-pad), and buttons
        // added to the normal one don't show up in the other.
        auto sprite = EditorButtonSprite::create(CCSprite::create("button.png"_spr), EditorBaseColor::LightBlue);
        auto button = CCMenuItemSpriteExtra::create(sprite, this, menu_selector(PhysicsEditorUI::onObjectPhysics));
        button->setID("object-physics-button"_spr);
        button->setPosition({ 0.f, 0.f });
        button->m_baseScale = 30.f / std::max(1.f, sprite->getScaledContentSize().width);
        button->setScale(button->m_baseScale);

        auto menu = CCMenu::create();
        menu->setID("physics-menu"_spr);
        menu->setContentSize({ 0.f, 0.f });
        menu->addChild(button);
        this->addChild(menu, 10);
        this->placePhysicsMenu();

        // Other mods may still move the buttons around, so place it again
        // once everything has been set up.
        Loader::get()->queueInMainThread([self = Ref<EditorUI>(this)] {
            static_cast<PhysicsEditorUI*>(self.data())->placePhysicsMenu();
            // Shows that the mod is running, and which version.
            Notification::create(fmt::format("Object Physics {} is on", Mod::get()->getVersion().toVString()), NotificationIcon::Info, 3.f)->show();
        });
        log::info("Added the Object Physics button");
        return true;
    }

    // Collects the area (in EditorUI coordinates) of every visible button.
    void collectButtons(CCNode* node, CCNode* skip, std::vector<CCRect>& out) {
        for (auto child : CCArrayExt<CCNode*>(node->getChildren())) {
            if (child == skip || !child->isVisible() || child == m_editorLayer) continue;
            if (typeinfo_cast<CCMenuItem*>(child) || typeinfo_cast<Button*>(child)) {
                auto const box = child->boundingBox();
                auto const lo = this->convertToNodeSpace(node->convertToWorldSpace({ box.getMinX(), box.getMinY() }));
                auto const hi = this->convertToNodeSpace(node->convertToWorldSpace({ box.getMaxX(), box.getMaxY() }));
                out.emplace_back(lo.x, lo.y, hi.x - lo.x, hi.y - lo.y);
            }
            else this->collectButtons(child, skip, out);
        }
    }

    // Finds an empty spot left of the copy / paste / edit buttons.
    void placePhysicsMenu() {
        auto menu = this->getChildByID("physics-menu"_spr);
        if (!menu) return;
        auto const win = CCDirector::get()->getWinSize();
        std::vector<CCRect> taken;
        this->collectButtons(this, menu, taken);

        constexpr float SIZE = 36.f;
        // Rows from top to bottom, then further and further to the left.
        for (float x = win.width - 135.f; x > win.width / 2; x -= 10.f) {
            for (float y = win.height - 60.f; y > 145.f; y -= 5.f) {
                CCRect const spot(x - SIZE / 2, y - SIZE / 2, SIZE, SIZE);
                bool const free = std::none_of(taken.begin(), taken.end(), [&](CCRect const& r) { return r.intersectsRect(spot); });
                if (free) {
                    menu->setPosition(CCPoint(x, y));
                    return;
                }
            }
        }
        menu->setPosition(CCPoint(win.width / 2, win.height / 2 + 60.f));
    }

    void showUI(bool show) {
        EditorUI::showUI(show);
        if (auto menu = this->getChildByID("physics-menu"_spr)) menu->setVisible(show);
    }

    void onObjectPhysics(CCObject*) {
        auto objects = this->getSelectedObjects();
        if (!objects || objects->count() == 0) {
            FLAlertLayer::create("Object Physics", "Select the <cy>objects</c> that should get physics first.", "OK")->show();
            return;
        }
        if (auto popup = PhysicsPopup::create(this)) popup->show();
    }
};
