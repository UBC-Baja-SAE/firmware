## Installation & Build
Install Project Chrono version 10 (make sure you also have eigen3)

```bash
git clone https://github.com/projectchrono/chrono.git
git switch --detach 10.0.0
git submodule update --init --recursive
```

Add the following CMake options in Release build (replace my paths with windows specific/user specific ones):
```
-DCH_ENABLE_MODULE_VEHICLE=ON
-DBUILD_DEMOS=OFF
-DBUILD_TESTING=OFF
-DCMAKE_INSTALL_PREFIX=/Users/bfrzn/chrono-install
-DCMAKE_INSTALL_NAME_DIR=/Users/bfrzn/chrono-install/lib
-DCH_ENABLE_MODULE_IRRLICHT=ON
-DIrrlicht_ROOT=/opt/homebrew
```

Also make sure to run the build script for vsg to vsg-build in root (it's in the gitignore) and make sure to get rid of the version control directory mappings bc they're annoying