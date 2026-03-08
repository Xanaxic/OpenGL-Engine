#version 330 core

in vec2 vTexCoord;

out vec4 FragColor;

uniform sampler2D uImage;
uniform bool uHorizontal;

void main() {
    vec2 texelSize = 1.0 / vec2(textureSize(uImage, 0));
    vec3 result = texture(uImage, vTexCoord).rgb * 0.227027;

    for (int index = 1; index < 5; ++index) {
        vec2 offset = uHorizontal
            ? vec2(texelSize.x * float(index), 0.0)
            : vec2(0.0, texelSize.y * float(index));
        float weight = index == 1 ? 0.1945946 : (index == 2 ? 0.1216216 : (index == 3 ? 0.054054 : 0.016216));
        result += texture(uImage, vTexCoord + offset).rgb * weight;
        result += texture(uImage, vTexCoord - offset).rgb * weight;
    }

    FragColor = vec4(result, 1.0);
}
