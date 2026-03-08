#version 330 core

in vec2 vTexCoord;

out float FragColor;

uniform sampler2D uSsaoInput;

void main() {
    vec2 texelSize = 1.0 / vec2(textureSize(uSsaoInput, 0));
    float result = 0.0;
    for (int x = -2; x <= 2; ++x) {
        for (int y = -2; y <= 2; ++y) {
            vec2 offset = vec2(float(x), float(y)) * texelSize;
            result += texture(uSsaoInput, vTexCoord + offset).r;
        }
    }
    FragColor = result / 25.0;
}
