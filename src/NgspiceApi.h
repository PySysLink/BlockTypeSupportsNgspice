#ifndef BLOCK_TYPE_SUPPORTS_NGSPICE_API_H
#define BLOCK_TYPE_SUPPORTS_NGSPICE_API_H

#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include <PySysLinkBase/DynamicLibrary.h>

namespace BlockTypeSupports::NgspiceSupport
{
    namespace DynamicLibrary = PySysLinkBase::DynamicLibrary;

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
            const std::vector<std::string> candidates = libraryPath.empty() ? GetDefaultNames() : std::vector<std::string>{libraryPath};
            std::string error;
            for (const std::string& candidate : candidates)
            {
                const std::string loadedPath = GetLoadedPath(candidate);
                this->library = loadedPath.empty() ? DynamicLibrary::Open(candidate) : this->OpenCopy(loadedPath);
                if (this->library != nullptr)
                {
                    break;
                }
                error = candidate + ": " + DynamicLibrary::GetError();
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
                this->Close();
                throw;
            }
        }

        ~NgspiceApi()
        {
            this->Close();
        }

        NgspiceApi(const NgspiceApi&) = delete;
        NgspiceApi& operator=(const NgspiceApi&) = delete;

    private:
        void* library = nullptr;
        std::filesystem::path copy; // Of the library, empty if it is the library itself

        static std::vector<std::string> GetDefaultNames()
        {
#ifdef _WIN32
            return {"ngspice.dll", "libngspice-0.dll"}; // The ones of its web page and of MSYS2
#else
            return {"libngspice.so.0", "libngspice.so"};
#endif
        }

        // The file of the library if it is already loaded, or empty
        static std::string GetLoadedPath(const std::string& library)
        {
            void* loadedLibrary = DynamicLibrary::Open(library, DynamicLibrary::ONLY_LOADED);
            if (loadedLibrary == nullptr)
            {
                return "";
            }
            const std::string path = DynamicLibrary::GetPathOf(DynamicLibrary::FindSymbol(loadedLibrary, "ngSpice_Init"));
            DynamicLibrary::Close(loadedLibrary);
            return path;
        }

        void* OpenCopy(const std::string& path)
        {
            static std::atomic<int> copies{0};
            this->copy = std::filesystem::temp_directory_path() /
                ("pysyslink_ngspice_" + std::to_string(::getpid()) + "_" + std::to_string(copies++) + DynamicLibrary::EXTENSION);
            std::filesystem::copy_file(std::filesystem::u8path(path), this->copy, std::filesystem::copy_options::overwrite_existing);
            void* library = DynamicLibrary::Open(this->copy.u8string());
            this->RemoveCopy();
            return library;
        }

        // In Linux the file is not needed once it is loaded, but in Windows it can not be removed until it is closed
        void RemoveCopy()
        {
            std::error_code error;
            std::filesystem::remove(this->copy, error);
        }

        void Close()
        {
            DynamicLibrary::Close(this->library);
            if (!this->copy.empty())
            {
                this->RemoveCopy();
            }
        }

        template <typename Function>
        void LoadFunction(Function& function, const char* name)
        {
            function = reinterpret_cast<Function>(DynamicLibrary::FindSymbol(this->library, name));
            if (function == nullptr)
            {
                throw std::runtime_error(std::string("The ngspice library does not have the function ") + name);
            }
        }
    };
} // namespace BlockTypeSupports::NgspiceSupport

#endif /* BLOCK_TYPE_SUPPORTS_NGSPICE_API_H */
