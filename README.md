# Rasterizer in C++

This project is a real-time 3D rasterizer implemented in C++. It uses SDL2 for rendering and supports multithreaded rendering, object loading, and texture mapping.

This project is inspired by [Sebastian Lague's 3D Rasterizer](https://www.youtube.com/watch?v=yyJ-hdISgnw) and is designed to be a learning tool for understanding 3D graphics programming.

<img width="1599" height="923" alt="photo" src="https://github.com/user-attachments/assets/22b94743-1e6a-444a-8ff7-afcb46c59da6" />
<img width="1080" height="720" alt="output" src="https://github.com/user-attachments/assets/3c231c71-8600-4943-9354-53da3601aaea" />


## Features
- **Real-time rendering**: Render 3D scenes interactively using SDL2.
- **Multithreaded proc
essing**: Efficient rendering using multiple threads.
- **Object loading**: Load `.obj` files with texture and normal data.
- **Texture mapping**: Apply textures to 3D models.
- **Custom math library**: Includes vector operations and transformations.

## Requirements
- C++17 or later
- CMake 3.15 or later
- SDL2 library

## Installation
1. Clone the repository:
    ```bash
    git clone https://github.com/edybostina/rasterizer.git
    cd rasterizer
    ```
2. Install SDL2:
    ```bash
    brew install sdl2                  # macOS
    sudo apt-get install libsdl2-dev   # Ubuntu
    sudo dnf install SDL2-devel        # Fedora
    sudo pacman -S sdl2                # Arch
    ```
3. Build the project:
    ```bash
    ./build.sh          # Release build (default)
    ./build.sh Debug    # Debug build
    ```

## Tests
After building, run the unit tests with:
```bash
ctest --test-dir build --output-on-failure
```
This includes a golden image test, which renders the main scene at 640x360 and compares it with `tests/golden/main.bmp`. On failure, the rendered image and a diff are written to `build/golden_output/`. If a change to the output is intended, regenerate the reference, look at it, and commit it:
```bash
cmake --build build --target update_golden
```

The unit tests use [doctest](https://github.com/doctest/doctest) (MIT), vendored in `tests/third_party/`.

## Usage
Run the application from the repository root (models and textures are loaded by relative path):
```bash
./build/bin/app
```

Render one frame of the main scene to a file, without opening a window:
```bash
./build/bin/app --headless --out frame.bmp
```

Time the renderer over N frames with a fixed camera, without a window:
```bash
./build/bin/app --bench 200
```

All modes accept `--scene main|rotation|tile`, `--width N` and `--height N`. The default size is 1920x1080. Without `--scene`, the window shows `tile`, and headless and benchmark runs use `main`:
```bash
./build/bin/app --headless --out small.bmp --scene tile --width 640 --height 360
```

## File Structure
- **`include/`**: Contains header files for core functionality.
- **`src/`**: Source files, including the entry point (`main.cpp`).
- **`build/`**: CMake build output; the binary is in `build/bin/`.
- **`objects/`**: Example `.obj` files for rendering.
- **`textures/`**: Texture files for models.

## Example Scene
The default scene includes:
- A cube with grass block texture.
- A fox model.
- A floor with tile texture.
- Trees.
- A guy with a hat (Dave).

## License
This project is licensed under the MIT License. See the [LICENSE](LICENSE) file for details.

## Acknowledgments
- SDL2 for rendering.
- BMP and OBJ file format references.

Enjoy building and experimenting with your own 3D scenes!
