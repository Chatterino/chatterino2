from conan import ConanFile
from conan.tools.files import copy
from conan.tools.cmake import CMakeToolchain
from os import path


class Chatterino(ConanFile):
    name = "Chatterino"
    requires = "boost/1.93.0", "hunspell/1.7.5", "openssl/3.6.5"
    settings = "os", "compiler", "build_type", "arch"
    default_options = {
        "with_benchmark": False,
        "openssl*:shared": True,
        "hunspell*:shared": False,
        # Keep this in sync with the `without_*` options from https://conan.io/center/recipes/boost
        "boost*:without_atomic": True,
        "boost*:without_charconv": False,
        "boost*:without_chrono": True,
        "boost*:without_cobalt": True,
        "boost*:without_context": True,
        "boost*:without_contract": True,
        "boost*:without_coroutine": True,
        "boost*:without_date_time": True,
        "boost*:without_exception": True,
        "boost*:without_fiber": True,
        "boost*:without_filesystem": True,
        "boost*:without_graph": True,
        "boost*:without_graph_parallel": True,
        "boost*:without_iostreams": True,
        "boost*:without_json": False,
        "boost*:without_locale": True,
        "boost*:without_log": True,
        "boost*:without_math": True,
        "boost*:without_mpi": True,
        "boost*:without_nowide": True,
        "boost*:without_process": True,
        "boost*:without_program_options": True,
        "boost*:without_python": True,
        "boost*:without_random": True,
        "boost*:without_regex": True,
        "boost*:without_serialization": True,
        "boost*:without_stacktrace": True,
        "boost*:without_test": True,
        "boost*:without_thread": True,
        "boost*:without_timer": True,
        "boost*:without_type_erasure": True,
        "boost*:without_url": True,
        "boost*:without_wave": True,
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
