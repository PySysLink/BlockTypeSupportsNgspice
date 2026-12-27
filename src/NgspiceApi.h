#ifndef BLOCK_TYPE_SUPPORTS_NGSPICE_API_H
#define BLOCK_TYPE_SUPPORTS_NGSPICE_API_H

#include <dlfcn.h>
#include <link.h>
#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace BlockTypeSupports::NgspiceSupport
{
    // The types of sharedspice.h, that is not needed to build the plugin
    struct NgspiceVecValue
    {
        char* name;
        double real;
        double imaginary;
        int isScale;
        int isComplex;
    };

    struct NgspiceVecValuesAll
    {
        int vectorCount;
        int vectorIndex;
        NgspiceVecValue** vectors;
    };

    using NgspiceSendChar = int (*)(char*, int, void*);
    using NgspiceSendStatus = int (*)(char*, int, void*);
    using NgspiceControlledExit = int (*)(int, int, int, int, void*);
    using NgspiceSendData = int (*)(NgspiceVecValuesAll*, int, int, void*);
    using NgspiceSendInitData = int (*)(void*, int, void*);
    using NgspiceBackgroundThreadRunning = int (*)(int, int, void*);
    using NgspiceGetSourceData = int (*)(double*, double, char*, int, void*);
    using NgspiceGetSyncData = int (*)(double, double*, double, int, int, int, void*);

    // The functions of one instance of the ngspice shared library. The state of ngspice is in global variables, so each
    // instance needs its own library. The first one is the library itself, and the next ones are copies of its file.
    class NgspiceApi
    {
    public:
        int (*init)(NgspiceSendChar, NgspiceSendStatus, NgspiceControlledExit, NgspiceSendData, NgspiceSendInitData, NgspiceBackgroundThreadRunning, void*) = nullptr;
        int (*initSync)(NgspiceGetSourceData, NgspiceGetSourceData, NgspiceGetSyncData, int*, void*) = nullptr;
        int (*reset)() = nullptr;
        int (*command)(char*) = nullptr;
        int (*setBreakpoint)(double) = nullptr;

        // Without a path, it is the library that the system finds
        explicit NgspiceApi(const std::string& libraryPath)
        {
            const std::vector<std::string> candidates = libraryPath.empty() ? std::vector<std::string>{"libngspice.so.0", "libngspice.so"} : std::vector<std::string>{libraryPath};
            std::string error;
            for (const std::string& candidate : candidates)
            {
                if (void* loadedLibrary = ::dlopen(candidate.c_str(), RTLD_NOW | RTLD_NOLOAD | RTLD_LOCAL))
                {
                    const std::string path = GetLibraryPath(loadedLibrary);
                    ::dlclose(loadedLibrary);
                    this->library = OpenCopy(path);
                }
                else
                {
                    this->library = ::dlopen(candidate.c_str(), RTLD_NOW | RTLD_LOCAL);
                }
                if (this->library != nullptr)
                {
                    break;
                }
                error = GetLoaderError();
            }
            if (this->library == nullptr)
            {
                throw std::runtime_error("Could not load the ngspice library: " + error);
            }

            try
            {
                this->LoadFunction(this->init, "ngSpice_Init");
                this->LoadFunction(this->initSync, "ngSpice_Init_Sync");
                this->LoadFunction(this->reset, "ngSpice_Reset");
                this->LoadFunction(this->command, "ngSpice_Command");
                this->LoadFunction(this->setBreakpoint, "ngSpice_SetBkpt");
            }
            catch (...)
            {
                ::dlclose(this->library);
                throw;
            }
        }

        ~NgspiceApi()
        {
            ::dlclose(this->library);
        }

        NgspiceApi(const NgspiceApi&) = delete;
        NgspiceApi& operator=(const NgspiceApi&) = delete;

    private:
        void* library = nullptr;

        static std::string GetLoaderError()
        {
            const char* error = ::dlerror();
            return error == nullptr ? "unknown error" : error;
        }

        static std::string GetLibraryPath(void* library)
        {
            link_map* map = nullptr;
            if (::dlinfo(library, RTLD_DI_LINKMAP, &map) != 0)
            {
                throw std::runtime_error("Could not find the file of the ngspice library: " + GetLoaderError());
            }
            return map->l_name;
        }

        // The file is not needed once it is loaded
        static void* OpenCopy(const std::string& path)
        {
            static std::atomic<int> copies{0};
            const auto copy = std::filesystem::temp_directory_path() / ("pysyslink_ngspice_" + std::to_string(::getpid()) + "_" + std::to_string(copies++) + ".so");
            std::filesystem::copy_file(path, copy, std::filesystem::copy_options::overwrite_existing);
            void* library = ::dlopen(copy.c_str(), RTLD_NOW | RTLD_LOCAL);
            std::error_code error;
            std::filesystem::remove(copy, error);
            return library;
        }

        template <typename Function>
        void LoadFunction(Function& function, const char* name)
        {
            function = reinterpret_cast<Function>(::dlsym(this->library, name));
            if (function == nullptr)
            {
                throw std::runtime_error("The ngspice library " + GetLibraryPath(this->library) + " does not have the function " + name);
            }
        }
    };
} // namespace BlockTypeSupports::NgspiceSupport

#endif /* BLOCK_TYPE_SUPPORTS_NGSPICE_API_H */
