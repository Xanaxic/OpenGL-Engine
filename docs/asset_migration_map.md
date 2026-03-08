# Asset Migration Map

## Runtime roots

- Shader root: `assets/shaders/`
- Model root: `assets/models/`
- Texture root: `assets/textures/`
- Materials root: `assets/materials/`
- Scenes root: `assets/scenes/`

## Temporary compatibility

- `Paths::shader()` falls back to `src/shaders/`
- `Paths::model()` falls back to `res/models/`
- `Paths::texture()` falls back to `res/textures/`

## Pending migrations

- `res/models/**` -> `assets/models/**`
- `res/textures/**` -> `assets/textures/**`
- `src/shaders/**` -> `assets/shaders/**`
