Import("env")

import os


def write_build_version(target, source, env):
    counter_path = os.path.join(env.subst("$PROJECT_DIR"), ".pio", "build_number")
    os.makedirs(os.path.dirname(counter_path), exist_ok=True)
    try:
        with open(counter_path, "r", encoding="utf-8") as counter_file:
            build_number = int(counter_file.read().strip()) + 1
    except FileNotFoundError:
        build_number = 1

    with open(counter_path, "w", encoding="utf-8") as counter_file:
        counter_file.write(f"{build_number}\n")
    with open(str(target[0]), "w", encoding="utf-8") as header_file:
        header_file.write(f'#define OPENBOOMBOX_BUILD_VERSION "{build_number}"\n')
    print(f"OpenBoombox build {build_number}")


env.Append(CPPPATH=["$BUILD_DIR"])
version_header = env.Command("$BUILD_DIR/build_version.h", [], write_build_version)
env.AlwaysBuild(version_header)
env.Depends("$BUILD_DIR/src/main.cpp.o", version_header)
