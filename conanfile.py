from conan import ConanFile
from conan.tools.files import copy
from conan.tools.cmake import CMakeToolchain
from os import path


class Chatterino(ConanFile):
    name = "Chatterino"
    requires = "boost/1.91.0", "hunspell/1.7.5", "openssl/3.6.5"
    settings = "os", "compiler", "build_type", "arch"
    default_options = {
        "&:with_benchmark": False,
        "openssl*:shared": True,
        "boost*:header_only": True,
        "hunspell*:shared": False,
    }
    options = {
        "with_benchmark": [True, False],
    }
    generators = "CMakeDeps"

    def requirements(self):
        if self.options.get_safe("with_benchmark", False):
            self.requires("benchmark/1.9.0")

    def generate(self):
        tc = CMakeToolchain(self)
        tc.blocks.remove("compilers")
        tc.blocks.remove("cmake_flags_init")
        tc.blocks.remove("cppstd")
        tc.blocks.remove("libcxx")
        tc.blocks.remove("generic_system")
        tc.blocks.remove("user_toolchain")
        tc.blocks.remove("output_dirs")
        tc.blocks.remove("apple_system")
        tc.user_presets_path = False
        tc.generate()

        def copy_bin(dep, selector, subdir):
            src = path.realpath(dep.cpp_info.bindirs[0])
            dst = path.realpath(path.join(self.build_folder, subdir))

            if src == dst:
                return

            copy(self, selector, src, dst, keep_path=False)

        for dep in self.dependencies.values():
            # macOS
            copy_bin(dep, "*.dylib", "bin")
            # Windows
            copy_bin(dep, "*.dll", "bin")
            copy_bin(dep, "*.dll", "Chatterino2")  # used in CI
            # Linux
            libdirs = dep.cpp_info.libdirs
            if len(libdirs) > 0:
                copy(
                    self,
                    "*.so*",
                    libdirs[0],
                    path.join(self.build_folder, "bin"),
                    keep_path=False,
                )
