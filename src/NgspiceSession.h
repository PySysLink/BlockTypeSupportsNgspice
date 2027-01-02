#ifndef BLOCK_TYPE_SUPPORTS_NGSPICE_SESSION_H
#define BLOCK_TYPE_SUPPORTS_NGSPICE_SESSION_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include <PySysLinkBase/Logging.h>
#include "NgspiceApi.h"

namespace BlockTypeSupports::NgspiceSupport
{
    // A transient simulation of a circuit that advances step by step. ngspice simulates in its own thread, and it waits
    // inside of the synchronization callback when it reaches the end of each step.
    class NgspiceSession
    {
    private:
        struct Source
        {
            char type; // v or i
            std::size_t index;
        };

        NgspiceApi api;
        std::vector<std::string> outputNames;
        std::vector<std::string> outputVectors; // Names of the outputs in the data of ngspice
        std::map<std::string, Source> sources;

        // The next ones are shared with the thread of ngspice
        std::mutex mutex;
        std::condition_variable condition;
        std::vector<double> inputs;
        std::vector<double> outputs;
        double outputsTime = -1.0;
        double targetTime = 0.0;
        bool isWaiting = false; // At the target time
        bool isRunning = false;
        bool isShuttingDown = false;
        std::string failure;
        std::string messages; // Last errors and warnings of ngspice
        int activeCallbacks = 0;

        // The callbacks are called from C code, so the exceptions cannot leave them
        template <typename Function>
        static int RunCallback(void* userData, Function function) noexcept
        {
            auto* session = static_cast<NgspiceSession*>(userData);
            std::unique_lock<std::mutex> lock(session->mutex);
            session->activeCallbacks++;
            try
            {
                function(*session, lock);
            }
            catch (const std::exception& e)
            {
                if (session->failure.empty())
                {
                    session->failure = e.what();
                }
            }
            session->activeCallbacks--;
            session->condition.notify_all();
            return 0;
        }

        static std::string ToLower(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
            return text;
        }

        // v(out) is the vector out, and i(v1) is the vector v1#branch
        static std::string GetVectorName(const std::string& outputName)
        {
            const std::string name = ToLower(outputName);
            if (name.size() > 3 && name.back() == ')' && (name.rfind("v(", 0) == 0 || name.rfind("i(", 0) == 0))
            {
                return name.substr(2, name.size() - 3) + (name[0] == 'i' ? "#branch" : "");
            }
            return name;
        }

        static double GetTolerance(double time)
        {
            return 1e-9 * std::abs(time) + 1e-18;
        }

        static std::filesystem::path CheckNetlist(const std::string& netlistPath)
        {
            const auto path = std::filesystem::absolute(netlistPath);
            std::ifstream netlist(path);
            if (netlistPath.empty() || !std::filesystem::is_regular_file(path) || !netlist)
            {
                throw std::invalid_argument("Could not read the netlist: " + path.string());
            }
            if (path.string().find_first_of("'\"\r\n") != std::string::npos)
            {
                throw std::invalid_argument("The path of a netlist cannot have quotes: " + path.string());
            }

            bool hasTransientAnalysis = false;
            std::string line;
            std::getline(netlist, line); // Title
            while (std::getline(netlist, line))
            {
                line = ToLower(line.substr(std::min(line.find_first_not_of(" \t"), line.size())));
                const std::string directive = line.substr(0, line.find_first_of(" \t\r"));
                if (directive == ".control")
                {
                    throw std::invalid_argument("The netlist has a .control section, but the block controls the simulation");
                }
                hasTransientAnalysis = hasTransientAnalysis || directive == ".tran";
            }
            if (!hasTransientAnalysis)
            {
                throw std::invalid_argument("The netlist must have a .tran analysis: " + path.string());
            }
            return path;
        }

        void RunCommand(std::string command, const std::string& errorMessage)
        {
            const int result = this->api.command(command.data());
            std::lock_guard<std::mutex> lock(this->mutex);
            if (result != 0 || !this->failure.empty())
            {
                throw std::runtime_error(this->GetErrorMessage(this->failure.empty() ? errorMessage : this->failure));
            }
        }

        std::string GetErrorMessage(const std::string& message) const
        {
            return this->messages.empty() ? message : message + "\nMessages of ngspice:\n" + this->messages;
        }

        // Runs until the target time. Needs the lock.
        std::vector<double> WaitForTarget(std::unique_lock<std::mutex>& lock)
        {
            this->condition.wait(lock, [this] { return this->isWaiting || !this->isRunning || !this->failure.empty(); });
            if (!this->failure.empty())
            {
                throw std::runtime_error(this->GetErrorMessage(this->failure));
            }
            if (std::abs(this->outputsTime - this->targetTime) > GetTolerance(this->targetTime))
            {
                throw std::runtime_error(this->GetErrorMessage(
                    this->isWaiting ? "ngspice did not give the values at " + std::to_string(this->targetTime) + " s. The start time of the .tran analysis must be 0."
                                    : "ngspice ended before " + std::to_string(this->targetTime) + " s. The stop time of the .tran analysis must cover the simulation."));
            }
            return this->outputs;
        }

        void Stop() noexcept
        {
            std::unique_lock<std::mutex> lock(this->mutex);
            this->isShuttingDown = true;
            this->condition.notify_all();
            if (this->isRunning)
            {
                lock.unlock();
                std::string command = "bg_halt";
                this->api.command(command.data());
                lock.lock();
            }
            this->condition.wait(lock, [this] { return !this->isRunning && this->activeCallbacks == 0; });
        }

        void ReadData(const NgspiceVecValuesAll& data)
        {
            std::map<std::string, double> values;
            for (int i = 0; i < data.vectorCount; i++)
            {
                values[ToLower(data.vectors[i]->name)] = data.vectors[i]->real;
            }
            for (std::size_t i = 0; i < this->outputVectors.size(); i++)
            {
                const auto value = values.find(this->outputVectors[i]);
                if (value == values.end())
                {
                    std::string available;
                    for (const auto& [name, unused] : values)
                    {
                        available += (available.empty() ? "" : ", ") + name;
                    }
                    throw std::runtime_error("The output " + this->outputNames[i] + " is not in the simulation, that has: " + available);
                }
                this->outputs[i] = value->second;
            }
            this->outputsTime = values.at("time");
        }

        // Called in the thread of ngspice before each time step
        void PrepareTimeStep(double time, double& timeStep, std::unique_lock<std::mutex>& lock)
        {
            if (time > this->targetTime + GetTolerance(this->targetTime))
            {
                throw std::runtime_error("ngspice advanced after the end of the step");
            }
            if (time == 0.0 && this->targetTime == 0.0 && this->outputsTime != 0.0)
            {
                // With uic, ngspice does not solve the circuit at time 0. The first outputs are the ones after a very short step.
                timeStep *= 1e-5;
                this->targetTime = timeStep;
                return;
            }
            if (std::abs(time - this->targetTime) <= GetTolerance(this->targetTime))
            {
                this->isWaiting = true;
                this->condition.notify_all();
                this->condition.wait(lock, [this] { return !this->isWaiting || this->isShuttingDown; });
                if (this->isShuttingDown)
                {
                    return;
                }
                // ngspice makes a time point there, and it restarts the integration after it, because the inputs change.
                // Without the lock, as it may write messages.
                const double breakpoint = this->targetTime;
                lock.unlock();
                this->api.setBreakpoint(breakpoint);
                lock.lock();
            }

            // Without a very short step at the end
            const double remainingTime = this->targetTime - time;
            if (timeStep >= remainingTime)
            {
                timeStep = remainingTime;
            }
            else if (timeStep > 0.9 * remainingTime)
            {
                timeStep = remainingTime / 2;
            }
        }

        double GetSourceValue(const char* name, char type) const
        {
            const auto source = this->sources.find(ToLower(name));
            if (source == this->sources.end() || source->second.type != type)
            {
                throw std::runtime_error("The external source " + std::string(name) + " is not in InputSources");
            }
            return this->inputs[source->second.index];
        }

        void AddMessage(const std::string& message)
        {
            // Messages start with the stream where ngspice would write them
            const bool isError = message.rfind("stderr", 0) == 0;
            const std::string text = message.substr(std::min<std::size_t>(message.find(' '), message.size() - 1) + 1);
            PSL_LOG(isError ? PSL_LEVEL_WARNING : PSL_LEVEL_DEBUG, "plugin/ngspice", "ngspice: {}", text);
            if (isError)
            {
                constexpr std::size_t maximumSize = 4096;
                this->messages += text + "\n";
                if (this->messages.size() > maximumSize)
                {
                    this->messages.erase(0, this->messages.size() - maximumSize);
                }
            }
        }

        static int OnMessage(char* text, int, void* userData)
        {
            return RunCallback(userData, [&](NgspiceSession& session, auto&) { session.AddMessage(text); });
        }

        static int OnStatus(char*, int, void*) { return 0; }

        static int OnExit(int status, int, int, int, void* userData)
        {
            return RunCallback(userData, [&](NgspiceSession& session, auto&) {
                session.isRunning = false;
                throw std::runtime_error("ngspice ended with an error, status " + std::to_string(status));
            });
        }

        static int OnData(NgspiceVecValuesAll* data, int, int, void* userData)
        {
            return RunCallback(userData, [&](NgspiceSession& session, auto&) { session.ReadData(*data); });
        }

        static int OnInitialData(void*, int, void*) { return 0; }

        static int OnThreadStateChanged(int isStopped, int, void* userData)
        {
            return RunCallback(userData, [&](NgspiceSession& session, auto&) { session.isRunning = !isStopped; });
        }

        static int OnVoltageSource(double* value, double, char* name, int, void* userData)
        {
            return RunCallback(userData, [&](NgspiceSession& session, auto&) { *value = session.GetSourceValue(name, 'v'); });
        }

        static int OnCurrentSource(double* value, double, char* name, int, void* userData)
        {
            return RunCallback(userData, [&](NgspiceSession& session, auto&) { *value = session.GetSourceValue(name, 'i'); });
        }

        static int OnSynchronization(double time, double* timeStep, double, int isStepRepeated, int, int location, void* userData)
        {
            return RunCallback(userData, [&](NgspiceSession& session, std::unique_lock<std::mutex>& lock) {
                // The location 0 is before a step, and the 1 is after it
                if (location == 0 && !isStepRepeated && session.failure.empty() && !session.isShuttingDown)
                {
                    session.PrepareTimeStep(time, *timeStep, lock);
                }
            });
        }

    public:
        NgspiceSession(const std::string& libraryPath, const std::string& netlistPath, const std::vector<std::string>& inputSources, const std::vector<std::string>& outputs)
            : api(libraryPath), outputNames(outputs), inputs(inputSources.size(), 0.0), outputs(outputs.size(), 0.0)
        {
            for (std::size_t i = 0; i < inputSources.size(); i++)
            {
                const std::string name = ToLower(inputSources[i]);
                if (name.empty() || (name[0] != 'v' && name[0] != 'i'))
                {
                    throw std::invalid_argument("The input sources must be voltage (V...) or current (I...) sources, but there is one called '" + inputSources[i] + "'");
                }
                if (!this->sources.insert({name, Source{name[0], i}}).second)
                {
                    throw std::invalid_argument("The input source " + inputSources[i] + " is repeated");
                }
            }
            for (const auto& name : outputs)
            {
                this->outputVectors.push_back(GetVectorName(name));
            }
            const auto path = CheckNetlist(netlistPath);

            this->api.init(&OnMessage, &OnStatus, &OnExit, &OnData, &OnInitialData, &OnThreadStateChanged, this);
            this->api.initSync(&OnVoltageSource, &OnCurrentSource, &OnSynchronization, nullptr, this);
            // With "/" also in Windows, as "\" is special for ngspice
            this->RunCommand("source '" + path.generic_string() + "'", "ngspice could not load the netlist " + path.string());
        }

        ~NgspiceSession()
        {
            this->Stop();
            this->api.reset();
        }

        NgspiceSession(const NgspiceSession&) = delete;
        NgspiceSession& operator=(const NgspiceSession&) = delete;

        // Outputs at time 0, with all the inputs at 0
        std::vector<double> Start()
        {
            this->isRunning = true;
            try
            {
                this->RunCommand("bg_run", "ngspice could not start the simulation");
            }
            catch (...)
            {
                std::lock_guard<std::mutex> lock(this->mutex);
                this->isRunning = false;
                throw;
            }
            std::unique_lock<std::mutex> lock(this->mutex);
            return this->WaitForTarget(lock);
        }

        // Outputs at a later time, with constant inputs since the last one
        std::vector<double> AdvanceTo(double time, const std::vector<double>& inputs)
        {
            std::unique_lock<std::mutex> lock(this->mutex);
            this->inputs = inputs;
            this->targetTime = time;
            this->isWaiting = false;
            this->condition.notify_all();
            return this->WaitForTarget(lock);
        }
    };
} // namespace BlockTypeSupports::NgspiceSupport

#endif /* BLOCK_TYPE_SUPPORTS_NGSPICE_SESSION_H */
