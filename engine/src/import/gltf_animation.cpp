#include "import/gltf_animation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace engine {
namespace {

constexpr float kMomentsPerSecond = 30.0f;
constexpr float kLongestAnimation = 600.0f; // seconds

BonePlace PlaceOf(const cgltf_node& node) {
    if (node.has_matrix) {
        float numbers[16];
        cgltf_node_transform_local(&node, numbers);
        const Transform transform = ToTransform(ToMatrix(numbers));
        return {transform.position, FromDegrees(transform.rotation), transform.scale};
    }
    BonePlace place;
    if (node.has_translation) {
        place.position = {node.translation[0], node.translation[1], node.translation[2]};
    }
    if (node.has_rotation) {
        place.rotation = Normalize(Quaternion{node.rotation[0], node.rotation[1],
                                              node.rotation[2], node.rotation[3]});
    }
    if (node.has_scale) {
        place.scale = {node.scale[0], node.scale[1], node.scale[2]};
    }
    return place;
}

Matrix4 PlaceInFile(const cgltf_node& node) {
    float numbers[16];
    cgltf_node_transform_world(&node, numbers);
    return ToMatrix(numbers);
}

// One value that changes over time, such as the rotation of one bone.
struct Track {
    std::vector<float> times;
    std::vector<float> values;
    std::size_t width = 3; // numbers per value
    cgltf_interpolation_type kind = cgltf_interpolation_type_linear;

    bool IsUsable() const {
        const std::size_t perKey = kind == cgltf_interpolation_type_cubic_spline ? 3 : 1;
        return !times.empty() && values.size() == times.size() * width * perKey;
    }

    std::array<float, 4> At(float time) const {
        // A key that is almost reached counts. Without this, sudden steps can come too
        // late, because the times in a file are rounded.
        constexpr float kAlmost = 0.0001f;
        const auto after = std::upper_bound(times.begin(), times.end(), time + kAlmost);
        const auto next = static_cast<std::size_t>(after - times.begin());
        const std::size_t b = std::min(next, times.size() - 1);
        const std::size_t a = next > 0 ? next - 1 : 0;
        const float pause = times[b] - times[a];
        const float share =
            pause > 0.0f ? std::clamp((time - times[a]) / pause, 0.0f, 1.0f) : 0.0f;

        std::array<float, 4> result{};
        if (kind == cgltf_interpolation_type_cubic_spline) {
            // Every key has three values: how steep the curve arrives, the point
            // itself, and how steep it leaves.
            const auto get = [&](std::size_t key, std::size_t which, std::size_t i) {
                return values[(key * 3 + which) * width + i];
            };
            const float s2 = share * share;
            const float s3 = s2 * share;
            for (std::size_t i = 0; i < width; ++i) {
                result[i] = (2 * s3 - 3 * s2 + 1) * get(a, 1, i) +
                            (s3 - 2 * s2 + share) * pause * get(a, 2, i) +
                            (3 * s2 - 2 * s3) * get(b, 1, i) + (s3 - s2) * pause * get(b, 0, i);
            }
            return result;
        }
        float shareA = 1.0f - share;
        float shareB = share;
        if (kind == cgltf_interpolation_type_step) {
            shareA = 1.0f;
            shareB = 0.0f;
        } else if (width == 4) {
            // Keys can be far apart, so turn at the same speed all the way.
            float agree = 0.0f;
            for (std::size_t i = 0; i < 4; ++i) {
                agree += values[a * 4 + i] * values[b * 4 + i];
            }
            const float sign = agree < 0.0f ? -1.0f : 1.0f;
            const float angle = std::acos(std::min(std::abs(agree), 1.0f));
            if (angle > 0.001f) {
                shareA = std::sin((1.0f - share) * angle) / std::sin(angle);
                shareB = std::sin(share * angle) / std::sin(angle);
            }
            shareB *= sign;
        }
        for (std::size_t i = 0; i < width; ++i) {
            result[i] = values[a * width + i] * shareA + values[b * width + i] * shareB;
        }
        return result;
    }
};

void Set(BonePlace& place, cgltf_animation_path_type path, const std::array<float, 4>& value) {
    if (path == cgltf_animation_path_type_translation) {
        place.position = {value[0], value[1], value[2]};
    } else if (path == cgltf_animation_path_type_rotation) {
        place.rotation = Normalize(Quaternion{value[0], value[1], value[2], value[3]});
    } else {
        place.scale = {value[0], value[1], value[2]};
    }
}

bool MovesTheNode(const cgltf_animation_channel& channel) {
    return channel.target_node && channel.sampler &&
           (channel.target_path == cgltf_animation_path_type_translation ||
            channel.target_path == cgltf_animation_path_type_rotation ||
            channel.target_path == cgltf_animation_path_type_scale);
}

} // namespace

std::vector<float> ReadNumbers(const cgltf_accessor* accessor, cgltf_size perItem) {
    if (!accessor || cgltf_num_components(accessor->type) != perItem) {
        return {};
    }
    std::vector<float> numbers(accessor->count * perItem);
    if (cgltf_accessor_unpack_floats(accessor, numbers.data(), numbers.size()) != numbers.size()) {
        return {};
    }
    return numbers;
}

Matrix4 ToMatrix(const float (&n)[16]) {
    return {{Vec3{n[0], n[1], n[2]}, Vec3{n[4], n[5], n[6]}, Vec3{n[8], n[9], n[10]}},
            {n[12], n[13], n[14]}};
}

GltfSkeleton::GltfSkeleton(ImportedFile& file, const cgltf_data& data,
                           const std::vector<const cgltf_node*>& roots)
    : file_(file), data_(data), used_(data.nodes_count), moves_(data.nodes_count),
      isBone_(data.nodes_count), onlyHolds_(data.nodes_count), boneOf_(data.nodes_count, -1),
      users_(data.meshes_count) {
    for (const cgltf_node* root : roots) {
        FindUsed(*root);
    }
    // First only what moves by itself.
    for (cgltf_size i = 0; i < data_.nodes_count; ++i) {
        if (const cgltf_skin* skin = used_[i] ? SkinOf(data_.nodes[i]) : nullptr) {
            for (cgltf_size n = 0; n < skin->joints_count; ++n) {
                moves_[IndexOf(*skin->joints[n])] = true;
            }
        } else if (used_[i] && data_.nodes[i].mesh && data_.nodes[i].skin) {
            file_.Warn("\"" + std::string(data_.nodes[i].name ? data_.nodes[i].name : "An object") +
                       "\" cannot move, because its bones are not in the file.");
        }
    }
    for (cgltf_size i = 0; i < data_.animations_count; ++i) {
        const cgltf_animation& animation = data_.animations[i];
        for (cgltf_size n = 0; n < animation.channels_count; ++n) {
            if (MovesTheNode(animation.channels[n])) {
                moves_[IndexOf(*animation.channels[n].target_node)] = true;
            }
        }
    }
    for (const cgltf_node* root : roots) {
        FindMoving(*root, false);
    }
    if (!anythingMoves_) { // only an animated camera, for example
        std::fill(moves_.begin(), moves_.end(), false);
        std::fill(isBone_.begin(), isBone_.end(), false);
        std::fill(onlyHolds_.begin(), onlyHolds_.end(), false);
    }
}

// Returns nullptr if there is none, or if it cannot be used.
const cgltf_skin* GltfSkeleton::SkinOf(const cgltf_node& node) const {
    const cgltf_skin* skin = node.mesh ? node.skin : nullptr;
    if (!skin || skin->joints_count == 0) {
        return nullptr;
    }
    const bool complete =
        std::all_of(skin->joints, skin->joints + skin->joints_count,
                    [this](const cgltf_node* joint) { return used_[IndexOf(*joint)]; });
    return complete ? skin : nullptr;
}

void GltfSkeleton::FindUsed(const cgltf_node& node) {
    used_[IndexOf(node)] = true;
    if (node.mesh) {
        ++users_[static_cast<std::size_t>(node.mesh - data_.meshes)];
    }
    for (cgltf_size i = 0; i < node.children_count; ++i) {
        FindUsed(*node.children[i]);
    }
}

GltfSkeleton::Below GltfSkeleton::FindMoving(const cgltf_node& node, bool parentMoves) {
    const std::size_t index = IndexOf(node);
    const bool moves = parentMoves || moves_[index];
    moves_[index] = moves;
    Below below;
    for (cgltf_size i = 0; i < node.children_count; ++i) {
        const Below child = FindMoving(*node.children[i], moves);
        below.moving = below.moving || child.moving;
        below.still = below.still || child.still;
    }
    const bool follows = moves || SkinOf(node);
    anythingMoves_ = anythingMoves_ || (node.mesh && follows);
    isBone_[index] = moves || below.moving;
    const bool isObject = !follows && (node.mesh || !isBone_[index] || below.still);
    onlyHolds_[index] = !follows && !isObject;
    return {isBone_[index], below.still || isObject};
}

void GltfSkeleton::AddBone(const cgltf_node& node) {
    if (!isBone_[IndexOf(node)]) {
        return;
    }
    std::vector<Bone>& bones = file_.model.skeleton.bones;
    boneOf_[IndexOf(node)] = static_cast<int>(bones.size());
    bones.push_back({.name = node.name ? node.name : "",
                     .parent = node.parent ? boneOf_[IndexOf(*node.parent)] : -1,
                     .rest = PlaceOf(node)});
}

int GltfSkeleton::Bind(const cgltf_node& node) {
    std::vector<Joint>& joints = file_.model.skeleton.joints;
    const cgltf_skin* skin = SkinOf(node);
    Bound bound{.firstJoint = joints.size()};
    if (const auto known = skins_.find(skin); skin && known != skins_.end()) {
        bound = known->second;
    } else {
        std::vector<Matrix4> toBones(skin ? skin->joints_count : 1);
        if (skin) {
            const std::vector<float> numbers = ReadNumbers(skin->inverse_bind_matrices, 16);
            for (std::size_t i = 0; i < toBones.size() && (i + 1) * 16 <= numbers.size(); ++i) {
                float one[16];
                std::copy_n(numbers.begin() + static_cast<std::ptrdiff_t>(i * 16), 16, one);
                toBones[i] = ToMatrix(one);
            }
        }
        // The mesh itself is moved to where it stands in the file. Then it has a sensible
        // size and place even while no animation is playing.
        const Matrix4 placement =
            PlaceInFile(skin ? *skin->joints[0] : node) * toBones[0];
        const auto undo = Inverse(placement);
        bound.placement = undo ? placement : Matrix4{};
        bound.joints = toBones.size();
        for (std::size_t i = 0; i < toBones.size(); ++i) {
            const cgltf_node& bone = skin ? *skin->joints[i] : node;
            joints.push_back({boneOf_[IndexOf(bone)], toBones[i] * undo.value_or(Matrix4{})});
        }
        if (skin) {
            skins_[skin] = bound;
        }
    }

    auto mesh = static_cast<std::size_t>(node.mesh - data_.meshes);
    if (users_[mesh] > 1) {
        file_.model.meshes.push_back(Model::Mesh(file_.model.meshes[mesh]));
        file_.meshNames.push_back(std::string(file_.meshNames[mesh]));
        mesh = file_.model.meshes.size() - 1;
    }
    bool damaged = false;
    for (MeshPart& part : file_.model.meshes[mesh].parts) {
        MeshData& data = part.data;
        if (!skin || data.joints.empty()) {
            data.joints.assign(data.vertices.size(), JointShares{});
        }
        for (JointShares& shares : data.joints) {
            for (std::uint16_t& joint : shares.joints) {
                if (joint >= bound.joints) {
                    damaged = true;
                    joint = 0;
                }
                joint = static_cast<std::uint16_t>(joint + bound.firstJoint);
            }
        }
        TransformMesh(data, bound.placement);
    }
    if (damaged) {
        file_.Warn("\"" + file_.meshNames[mesh] + "\" follows bones that do not exist.");
    }
    return static_cast<int>(mesh);
}

void GltfSkeleton::ReadAnimations() {
    Skeleton& skeleton = file_.model.skeleton;
    if (!anythingMoves_) {
        return;
    }
    for (cgltf_size i = 0; i < data_.animations_count; ++i) {
        ReadAnimation(data_.animations[i], i + 1);
    }
    if (skeleton.joints.size() > std::numeric_limits<std::uint16_t>::max()) {
        file_.model.error = "The model has too many bones.";
    }
}

void GltfSkeleton::ReadAnimation(const cgltf_animation& source, std::size_t number) {
    Skeleton& skeleton = file_.model.skeleton;
    const std::string wanted =
        source.name && *source.name ? source.name : "Animation " + std::to_string(number);
    std::string name = wanted;
    for (int copy = 2; skeleton.Find(name); ++copy) {
        name = wanted + " (" + std::to_string(copy) + ")";
    }

    struct Channel {
        std::size_t bone;
        cgltf_animation_path_type path;
        Track track;
    };
    std::vector<Channel> channels;
    float start = std::numeric_limits<float>::max();
    float end = std::numeric_limits<float>::lowest();
    for (cgltf_size i = 0; i < source.channels_count; ++i) {
        const cgltf_animation_channel& channel = source.channels[i];
        const int bone = MovesTheNode(channel) ? boneOf_[IndexOf(*channel.target_node)] : -1;
        if (bone < 0) {
            continue;
        }
        Track track;
        track.width = channel.target_path == cgltf_animation_path_type_rotation ? 4 : 3;
        track.kind = channel.sampler->interpolation;
        track.times = ReadNumbers(channel.sampler->input, 1);
        track.values = ReadNumbers(channel.sampler->output, track.width);
        if (!track.IsUsable()) {
            file_.Warn("A part of the animation \"" + name + "\" is damaged and was left out.");
            continue;
        }
        start = std::min(start, track.times.front());
        end = std::max(end, track.times.back());
        channels.push_back({static_cast<std::size_t>(bone), channel.target_path, std::move(track)});
    }
    if (channels.empty()) {
        return;
    }
    // Animations often begin at frame 1 and not at 0, but nobody wants to wait for that.
    const float length = end - start;
    if (!(length >= 0.0f && length <= kLongestAnimation)) {
        file_.Warn("The animation \"" + name + "\" is longer than ten minutes and was left out.");
        return;
    }
    const auto steps =
        static_cast<std::size_t>(std::max(std::ceil(length * kMomentsPerSecond - 0.01f), 0.0f));
    const std::size_t bones = skeleton.bones.size();
    Animation animation{.name = name, .length = length};
    animation.places.reserve((steps + 1) * bones);
    for (std::size_t step = 0; step <= steps; ++step) {
        for (const Bone& bone : skeleton.bones) {
            animation.places.push_back(bone.rest);
        }
        const float time =
            steps > 0 ? start + length * static_cast<float>(step) / static_cast<float>(steps)
                      : start;
        for (const Channel& channel : channels) {
            Set(animation.places[step * bones + channel.bone], channel.path,
                channel.track.At(time));
        }
    }
    skeleton.animations.push_back(std::move(animation));
}

} // namespace engine
