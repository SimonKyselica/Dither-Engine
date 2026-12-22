#pragma once

// Shaders are small programs that run on the graphics card. A vertex shader
// runs once per triangle corner, a fragment shader once per pixel.

namespace engine {

inline constexpr const char* kSceneVertexShader = R"glsl(
#version 330
#define MAX_LIGHTS 8

in vec3 vertexPosition;
in vec2 vertexTexCoord;
in vec3 vertexNormal;
in vec4 vertexColor;

uniform mat4 mvp;       // object space to screen
uniform mat4 matModel;  // object space to world space
uniform mat4 matNormal; // the same for directions

uniform vec2 snapGrid;  // half the grid size, or 0 to turn snapping off
uniform float warp;     // 0 = correct textures, 1 = PS1
uniform vec2 fogRange;  // start and end, or 0 to turn fog off

uniform int useLighting;
uniform float normalSign; // -1 when drawing the back of a surface
uniform vec3 ambientColor;
uniform int lightCount;
uniform vec4 lightPositions[MAX_LIGHTS]; // w = 0: xyz is a direction instead
uniform vec4 lightColors[MAX_LIGHTS];    // w = range

// All values are multiplied by `weight`, and the last part of texCoord is the
// weight itself. See the end of main().
out vec3 texCoord;
out vec4 shade; // rgb = light, a = fog

vec3 LightAt(vec3 position, vec3 normal) {
    vec3 total = ambientColor;
    for (int i = 0; i < lightCount; ++i) {
        vec3 toLight = lightPositions[i].xyz;
        float strength = 1.0;
        if (lightPositions[i].w > 0.5) {
            toLight -= position;
            float fade = max(1.0 - length(toLight) / lightColors[i].w, 0.0);
            strength = fade * fade;
        }
        strength *= max(dot(normal, normalize(toLight)), 0.0);
        total += lightColors[i].rgb * strength;
    }
    // Like the PS1, light may brighten a texture up to twice its own colour.
    return min(total, vec3(2.0));
}

void main() {
    vec4 position = mvp * vec4(vertexPosition, 1.0);
    float depth = position.w;

    // Vertex snapping: move the corner to the nearest point of a coarse grid.
    // Dividing by depth gives the place on the screen, from -1 to 1.
    if (snapGrid.x > 0.0 && depth > 0.0) {
        vec2 onScreen = position.xy / depth;
        position.xy = floor(onScreen * snapGrid + 0.5) / snapGrid * depth;
    }
    gl_Position = position;

    vec3 light = vec3(1.0);
    if (useLighting != 0) {
        vec3 worldPosition = (matModel * vec4(vertexPosition, 1.0)).xyz;
        vec3 worldNormal = normalize(mat3(matNormal) * vertexNormal) * normalSign;
        light = LightAt(worldPosition, worldNormal);
    }
    float fog = 0.0;
    if (fogRange.y > 0.0) {
        fog = clamp((depth - fogRange.x) / max(fogRange.y - fogRange.x, 0.001), 0.0, 1.0);
    }

    // Texture warping: the graphics card corrects values for depth by itself.
    // Multiplying by depth here and dividing by it again per pixel cancels that
    // correction, which gives the PS1's plain blend across the screen.
    float weight = mix(1.0, max(depth, 0.05), warp);
    texCoord = vec3(vertexTexCoord, 1.0) * weight;
    shade = vec4(vertexColor.rgb * light, fog) * weight;
}
)glsl";

inline constexpr const char* kSceneFragmentShader = R"glsl(
#version 330

in vec3 texCoord;
in vec4 shade;

uniform sampler2D texture0;
uniform vec4 colDiffuse; // the tint, and the opacity in the last number
uniform vec3 fogColor;
uniform int cutout; // leave out see-through pixels

out vec4 finalColor;

void main() {
    vec4 texel = texture(texture0, texCoord.xy / texCoord.z);
    // PS1 textures could have fully see-through pixels, for fences and leaves.
    if (cutout != 0 && texel.a < 0.5) {
        discard;
    }
    vec4 blended = shade / texCoord.z;
    vec3 color = min(texel.rgb * colDiffuse.rgb * blended.rgb, vec3(1.0));
    finalColor = vec4(mix(color, fogColor, blended.a), colDiffuse.a);
}
)glsl";

// Runs over the finished picture. Doing this last means that the sky and fully
// fogged objects get the same pattern, so there is no visible edge between them.
inline constexpr const char* kColorFragmentShader = R"glsl(
#version 330

in vec2 fragTexCoord;

uniform sampler2D texture0;
uniform int reduceColors;
uniform int useDithering;

out vec4 finalColor;

// The pattern built into the PS1's graphics chip.
const float kPattern[16] = float[16](
    -4.0,  0.0, -3.0,  1.0,
     2.0, -2.0,  3.0, -1.0,
    -3.0,  1.0, -4.0,  0.0,
     3.0, -1.0,  2.0, -2.0
);

void main() {
    vec3 color = texture(texture0, fragTexCoord).rgb;
    if (reduceColors != 0) {
        vec3 value = floor(color * 255.0 + 0.5); // 0 to 255
        if (useDithering != 0) {
            ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
            value = clamp(value + kPattern[cell.y * 4 + cell.x], 0.0, 255.0);
        }
        color = floor(value / 8.0) / 31.0; // 0 to 31, back to 0 to 1
    }
    finalColor = vec4(color, 1.0);
}
)glsl";

} // namespace engine
