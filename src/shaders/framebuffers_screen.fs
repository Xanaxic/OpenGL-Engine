#version 330 core
out vec4 FragColor;
in vec2 TexCoords;

uniform sampler2D screenTexture;
uniform int effectType; // 0 for normal, 1 for black and white, 2 for sharpen, 3 for blur, 4 for inversion

const float offset = 1.0 / 300.0;  

void main() {
    vec3 color = texture(screenTexture, TexCoords).rgb;
    // Define offsets outside of switch to avoid duplication
    vec2 offsets[9] = vec2[](
        vec2(-offset,  offset), // top-left
        vec2( 0.0f,    offset), // top-center
        vec2( offset,  offset), // top-right
        vec2(-offset,  0.0f),   // center-left
        vec2( 0.0f,    0.0f),   // center-center
        vec2( offset,  0.0f),   // center-right
        vec2(-offset, -offset), // bottom-left
        vec2( 0.0f,   -offset), // bottom-center
        vec2( offset, -offset)  // bottom-right
    );

    switch (effectType) {
        case 1: // Black and white
            float average = 0.2126 * color.r + 0.7152 * color.g + 0.0722 * color.b;
            FragColor = vec4(average, average, average, 1.0);
            break;
        case 2: // Sharpen
        case 3: // Edge-detection
            float kernel[9];
            if (effectType == 2) { // Sharpen kernel
                kernel = float[](
                    -1, -1, -1,
                    -1,  9, -1,
                    -1, -1, -1
                );
            } else if (effectType == 3) { // Edge-detection kernel
                kernel = float[](
                    1, 1, 1,
                    1, -8, 1,
                    1, 1, 1
                );
            }
            vec3 sampleTex[9];
            for(int i = 0; i < 9; i++)
            {
                sampleTex[i] = vec3(texture(screenTexture, TexCoords.st + offsets[i]));
            }
            vec3 col = vec3(0.0);
            for(int i = 0; i < 9; i++)
            col += sampleTex[i] * kernel[i];
            FragColor = vec4(col, 1.0);
            break;
        case 4: // Inversion
            FragColor = vec4(1.0 - color, 1.0);
            break;
        default: // Normal
            FragColor = vec4(color, 1.0);
    }
}
