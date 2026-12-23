#include "engine/component_types.h"

#include <algorithm>
#include <type_traits>
#include <utility>

#include "engine/project.h"
#include "engine/render_settings.h"

#include "json_text.h"

namespace engine {
namespace {

struct FieldOptions {
    float dragSpeed = 0.05f;
    float minimum = 0.0f;
    float maximum = 0.0f;
    std::vector<std::string> choices;
    std::string oldName;
    std::function<bool(const void*)> isUsed;
};

// Describes one field. `member` is a pointer to member, such as &Light::range:
// it says which field to use, for any object of that type.
template <typename Object, typename Member>
Field Describe(std::string name, FieldKind kind, Member Object::*member,
               FieldOptions options = {}) {
    // An enum is kept as a plain int inside a FieldValue.
    using Stored = std::conditional_t<std::is_same_v<Member, AssetId> || !std::is_enum_v<Member>,
                                      Member, int>;
    return {
        .name = std::move(name),
        .kind = kind,
        .get = [member](const void* object) -> FieldValue {
            return static_cast<Stored>(static_cast<const Object*>(object)->*member);
        },
        .set =
            [member](void* object, const FieldValue& value) {
                static_cast<Object*>(object)->*member = static_cast<Member>(std::get<Stored>(value));
            },
        .choices = std::move(options.choices),
        .dragSpeed = options.dragSpeed,
        .minimum = options.minimum,
        .maximum = options.maximum,
        .oldName = std::move(options.oldName),
        .isUsed = std::move(options.isUsed),
    };
}

template <Component T>
ComponentType DescribeComponent(std::string name, std::vector<Field> fields) {
    return {
        .name = std::move(name),
        .fields = std::move(fields),
        .find = [](World& world, Entity entity) -> void* { return world.TryGet<T>(entity); },
        .add = [](World& world, Entity entity) -> void* { return &world.Add<T>(entity); },
        .remove = [](World& world, Entity entity) { world.Remove<T>(entity); },
    };
}

std::vector<ComponentType> DescribeAll() {
    std::vector<ComponentType> types;
    types.push_back(DescribeComponent<Transform>(
        "Transform", {
                         Describe("position", FieldKind::Vector, &Transform::position),
                         Describe("rotation", FieldKind::Vector, &Transform::rotation,
                                  {.dragSpeed = 1.0f}),
                         Describe("scale", FieldKind::Vector, &Transform::scale),
                     }));
    types.back().removable = false;

    types.push_back(DescribeComponent<MeshRenderer>(
        "MeshRenderer", {
                            Describe("mesh", FieldKind::Mesh, &MeshRenderer::mesh),
                            Describe("material", FieldKind::Material, &MeshRenderer::material,
                                     {.oldName = "texture"}),
                            Describe("tint", FieldKind::Color, &MeshRenderer::tint),
                            Describe("lit", FieldKind::Bool, &MeshRenderer::lit),
                        }));

    types.push_back(DescribeComponent<Light>(
        "Light",
        {
            // Same order as the enum.
            Describe("type", FieldKind::Choice, &Light::type, {.choices = {"Point", "Directional"}}),
            Describe("color", FieldKind::Color, &Light::color),
            Describe("intensity", FieldKind::Float, &Light::intensity,
                     {.dragSpeed = 0.02f, .minimum = 0.0f, .maximum = 100.0f}),
            Describe("range", FieldKind::Float, &Light::range,
                     {.minimum = 0.01f,
                      .maximum = 1000.0f,
                      .isUsed =
                          [](const void* light) {
                              return static_cast<const Light*>(light)->type == Light::Type::Point;
                          }}),
        }));

    types.push_back(DescribeComponent<Camera>(
        "Camera", {
                      Describe("fieldOfView", FieldKind::Float, &Camera::fieldOfView,
                               {.dragSpeed = 0.2f, .minimum = 10.0f, .maximum = 150.0f}),
                  }));

    const auto hasOwnSize = [](const void* collider) {
        return static_cast<const Collider*>(collider)->shape != Collider::Shape::Mesh;
    };
    types.push_back(DescribeComponent<Collider>(
        "Collider",
        {
            // Same order as the enum.
            Describe("shape", FieldKind::Choice, &Collider::shape,
                     {.choices = {"Mesh", "Box", "Sphere", "Capsule"}}),
            Describe("center", FieldKind::Vector, &Collider::center, {.isUsed = hasOwnSize}),
            Describe("size", FieldKind::Vector, &Collider::size, {.isUsed = hasOwnSize}),
            Describe("trigger", FieldKind::Bool, &Collider::trigger),
        }));

    types.push_back(DescribeComponent<RigidBody>(
        "RigidBody", {
                         Describe("mass", FieldKind::Float, &RigidBody::mass,
                                  {.dragSpeed = 0.1f, .minimum = 0.01f, .maximum = 10000.0f}),
                     }));

    types.push_back(DescribeComponent<CharacterController>(
        "CharacterController",
        {
            Describe("height", FieldKind::Float, &CharacterController::height,
                     {.dragSpeed = 0.01f, .minimum = 0.1f, .maximum = 100.0f}),
            Describe("crouchHeight", FieldKind::Float, &CharacterController::crouchHeight,
                     {.dragSpeed = 0.01f, .minimum = 0.1f, .maximum = 100.0f}),
            Describe("radius", FieldKind::Float, &CharacterController::radius,
                     {.dragSpeed = 0.01f, .minimum = 0.05f, .maximum = 50.0f}),
            Describe("stepHeight", FieldKind::Float, &CharacterController::stepHeight,
                     {.dragSpeed = 0.01f, .minimum = 0.0f, .maximum = 50.0f}),
            Describe("steepestSlope", FieldKind::Float, &CharacterController::steepestSlope,
                     {.dragSpeed = 0.2f, .minimum = 0.0f, .maximum = 89.0f}),
        }));

    types.push_back(DescribeComponent<Animator>(
        "Animator", {
                        Describe("animation", FieldKind::Animation, &Animator::animation),
                        Describe("loop", FieldKind::Bool, &Animator::loop),
                        Describe("speed", FieldKind::Float, &Animator::speed,
                                 {.dragSpeed = 0.01f, .minimum = 0.0f, .maximum = 100.0f}),
                        Describe("blendTime", FieldKind::Float, &Animator::blendTime,
                                 {.dragSpeed = 0.01f, .minimum = 0.0f, .maximum = 10.0f}),
                    }));

    types.push_back(DescribeComponent<Sound>(
        "Sound", {
                     Describe("file", FieldKind::Sound, &Sound::file),
                     Describe("volume", FieldKind::Float, &Sound::volume,
                              {.dragSpeed = 0.01f, .minimum = 0.0f, .maximum = 10.0f}),
                     Describe("pitch", FieldKind::Float, &Sound::pitch,
                              {.dragSpeed = 0.01f, .minimum = 0.01f, .maximum = 100.0f}),
                     Describe("range", FieldKind::Float, &Sound::range,
                              {.minimum = 0.01f, .maximum = 1000.0f}),
                     Describe("loop", FieldKind::Bool, &Sound::loop),
                     Describe("playing", FieldKind::Bool, &Sound::playing),
                 }));
    return types;
}

} // namespace

const std::vector<ComponentType>& ComponentTypes() {
    static const std::vector<ComponentType> types = DescribeAll();
    return types;
}

const ComponentType* FindComponentType(std::string_view name) {
    const auto& types = ComponentTypes();
    const auto found = std::find_if(types.begin(), types.end(),
                                    [name](const auto& type) { return type.name == name; });
    return found != types.end() ? &*found : nullptr;
}

const std::vector<Field>& EnvironmentFields() {
    static const std::vector<Field> fields = {
        Describe("skyColor", FieldKind::Color, &Environment::skyColor),
        Describe("ambientColor", FieldKind::Color, &Environment::ambientColor),
        Describe("fogStart", FieldKind::Float, &Environment::fogStart,
                 {.dragSpeed = 0.1f, .minimum = 0.0f, .maximum = 1000.0f}),
        Describe("fogEnd", FieldKind::Float, &Environment::fogEnd,
                 {.dragSpeed = 0.1f, .minimum = 0.0f, .maximum = 1000.0f}),
        Describe("music", FieldKind::Sound, &Environment::music),
        Describe("musicVolume", FieldKind::Float, &Environment::musicVolume,
                 {.dragSpeed = 0.01f, .minimum = 0.0f, .maximum = 10.0f}),
    };
    return fields;
}

const std::vector<Field>& MaterialFields() {
    static const std::vector<Field> fields = {
        Describe("texture", FieldKind::Texture, &Material::texture),
        Describe("tint", FieldKind::Color, &Material::tint),
        // Same order as the enum.
        Describe("blend", FieldKind::Choice, &Material::blend,
                 {.choices = {"Solid", "Cutout", "Glass", "Glow"}}),
        Describe("opacity", FieldKind::Float, &Material::opacity,
                 {.dragSpeed = 0.01f, .minimum = 0.0f, .maximum = 1.0f}),
        Describe("lit", FieldKind::Bool, &Material::lit),
        Describe("twoSided", FieldKind::Bool, &Material::twoSided),
    };
    return fields;
}

const std::vector<Field>& ModelSettingsFields() {
    static const std::vector<Field> fields = {
        Describe("scale", FieldKind::Float, &ModelSettings::scale,
                 {.dragSpeed = 0.01f, .minimum = 0.0001f, .maximum = 10000.0f}),
        Describe("turn", FieldKind::Float, &ModelSettings::turn, {.dragSpeed = 1.0f}),
        Describe("longestEdge", FieldKind::Float, &ModelSettings::longestEdge,
                 {.minimum = 0.0f, .maximum = 1000.0f}),
        Describe("solid", FieldKind::Bool, &ModelSettings::solid),
    };
    return fields;
}

const std::vector<Field>& LookFields() {
    static const std::vector<Field> fields = {
        Describe("lowResolution", FieldKind::Bool, &RenderSettings::lowResolution),
        Describe("width", FieldKind::Integer, &RenderSettings::width,
                 {.minimum = 64, .maximum = 4096}),
        Describe("height", FieldKind::Integer, &RenderSettings::height,
                 {.minimum = 64, .maximum = 4096}),
        Describe("vertexSnapping", FieldKind::Bool, &RenderSettings::vertexSnapping),
        Describe("snapStep", FieldKind::Float, &RenderSettings::snapStep,
                 {.minimum = 0.25f, .maximum = 4.0f}),
        Describe("textureWarping", FieldKind::Bool, &RenderSettings::textureWarping),
        Describe("warpAmount", FieldKind::Float, &RenderSettings::warpAmount,
                 {.minimum = 0.0f, .maximum = 1.0f}),
        Describe("colorReduction", FieldKind::Bool, &RenderSettings::colorReduction),
        Describe("dithering", FieldKind::Bool, &RenderSettings::dithering),
        Describe("smallTextures", FieldKind::Bool, &RenderSettings::smallTextures),
        Describe("textureSize", FieldKind::Integer, &RenderSettings::textureSize,
                 {.minimum = 8, .maximum = 4096}),
        Describe("textureColors", FieldKind::Integer, &RenderSettings::textureColors,
                 {.minimum = 2, .maximum = 256}),
        Describe("lighting", FieldKind::Bool, &RenderSettings::lighting),
        Describe("fog", FieldKind::Bool, &RenderSettings::fog),
        Describe("choppyAnimation", FieldKind::Bool, &RenderSettings::choppyAnimation),
        Describe("posesPerSecond", FieldKind::Integer, &RenderSettings::posesPerSecond,
                 {.minimum = 1, .maximum = 60}),
    };
    return fields;
}

const std::vector<Field>& WindowFields() {
    static const std::vector<Field> fields = {
        Describe("fullscreen", FieldKind::Bool, &WindowSettings::fullscreen),
        Describe("width", FieldKind::Integer, &WindowSettings::width,
                 {.minimum = 320, .maximum = 16384}),
        Describe("height", FieldKind::Integer, &WindowSettings::height,
                 {.minimum = 240, .maximum = 16384}),
        Describe("icon", FieldKind::Texture, &WindowSettings::icon),
    };
    return fields;
}

std::string FieldsToText(const std::vector<Field>& fields, const void* object) {
    return ToReadableText(FieldsToJson(fields, object));
}

std::string FieldsFromText(std::string_view text, const std::vector<Field>& fields, void* object) {
    std::string error;
    const auto json = ParseJson(text, error);
    if (!json) {
        return error;
    }
    std::vector<std::string> problems;
    ReadFields(*json, "The file", fields, object, problems);
    for (const std::string& problem : problems) {
        error += error.empty() ? problem : "\n" + problem;
    }
    return error;
}

} // namespace engine
