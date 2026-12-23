#pragma once

#include <map>
#include <vector>

#include "external/cgltf.h"

#include "import/import.h"

namespace engine {

// The numbers of an accessor, or nothing if it is missing or has another size.
std::vector<float> ReadNumbers(const cgltf_accessor* accessor, cgltf_size perItem);

Matrix4 ToMatrix(const float (&numbers)[16]);

// Finds out what moves in a glTF file, and fills in ImportedFile::model.skeleton.
//
// A file has two ways to move something. Either a mesh bends with the bones of a skin,
// or an animation moves a whole object, and everything that is attached to it. Here,
// both are the same: such an object counts as a bone that its whole mesh follows.
class GltfSkeleton {
public:
    GltfSkeleton(ImportedFile& file, const cgltf_data& data,
                 const std::vector<const cgltf_node*>& roots);

    // Whether the object of this node follows bones.
    bool Moves(const cgltf_node& node) const { return moves_[IndexOf(node)] || SkinOf(node); }

    // Whether the node is there only to hold bones, like the armature in Blender.
    bool OnlyHoldsBones(const cgltf_node& node) const { return onlyHolds_[IndexOf(node)]; }

    // Call this for all nodes, with parents before their children.
    void AddBone(const cgltf_node& node);

    // Connects the mesh of a moving node with the bones, after all of them are there.
    // Returns the mesh to use, because another object may need the original as it is.
    int Bind(const cgltf_node& node);

    void ReadAnimations();

private:
    struct Below {
        bool moving = false;
        bool still = false;
    };

    std::size_t IndexOf(const cgltf_node& node) const {
        return static_cast<std::size_t>(&node - data_.nodes);
    }
    const cgltf_skin* SkinOf(const cgltf_node& node) const;
    void FindUsed(const cgltf_node& node);
    Below FindMoving(const cgltf_node& node, bool parentMoves);
    std::size_t AddJoints(const cgltf_skin& skin);
    void ReadAnimation(const cgltf_animation& source, std::size_t number);

    // How the mesh of a skin, or of an object, is placed in the file.
    struct Bound {
        std::size_t firstJoint = 0;
        std::size_t joints = 1;
        Matrix4 placement;
    };

    ImportedFile& file_;
    const cgltf_data& data_;
    // One item for each node.
    std::vector<bool> used_;
    std::vector<bool> moves_; // because of an animation or a bone, its own or a parent's
    std::vector<bool> isBone_;
    std::vector<bool> onlyHolds_;
    std::vector<int> boneOf_;
    std::vector<int> users_; // of each mesh
    std::map<const cgltf_skin*, Bound> skins_;
    bool anythingMoves_ = false;
};

} // namespace engine
