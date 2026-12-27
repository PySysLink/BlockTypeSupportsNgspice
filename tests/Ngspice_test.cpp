#include <gtest/gtest.h>

#include <PySysLinkBase/SpdlogManager.h>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "LoggerInstance.h"
#include "SimulationBlockNgspice.h"

using namespace PySysLinkBase;
using BlockTypeSupports::NgspiceSupport::NgspiceApi;
using BlockTypeSupports::NgspiceSupport::SimulationBlockNgspice;

namespace
{
    std::string GetNetlistPath(const std::string& name)
    {
        return std::string(NETLISTS_DIR) + "/" + name + ".cir";
    }

    class Ngspice : public testing::Test
    {
        protected:
            void SetUp() override
            {
                if (!spdlog::get("default_pysyslink"))
                {
                    SpdlogManager::ConfigureDefaultLogger();
                }
                SpdlogManager::SetLogLevel(LogLevel::off);
                BlockTypeSupports::NgspiceSupport::LoggerInstance::SetLogger(spdlog::get("default_pysyslink"));
                try
                {
                    NgspiceApi api(NGSPICE_LIBRARY_PATH);
                }
                catch (const std::exception& e)
                {
                    GTEST_SKIP() << e.what();
                }
            }

            std::shared_ptr<SimulationBlockNgspice> CreateBlock(const std::string& netlistPath, std::vector<std::string> inputs, std::vector<std::string> outputs, double period = 1e-3)
            {
                const std::string type = "FullySupportedSignalValue.double";
                return std::make_shared<SimulationBlockNgspice>(std::map<std::string, ConfigurationValue>{
                    {"Id", std::string("block")}, {"Name", std::string("block")},
                    {"InputPortNumber", static_cast<int>(inputs.size())}, {"OutputPortNumber", static_cast<int>(outputs.size())},
                    {"InputPortTypes", std::vector<std::string>(inputs.size(), type)}, {"OutputPortTypes", std::vector<std::string>(outputs.size(), type)},
                    {"NetlistPath", netlistPath}, {"NgspiceLibraryPath", std::string(NGSPICE_LIBRARY_PATH)},
                    {"InputSources", inputs}, {"OutputVectors", outputs}, {"SampleTime", period}}, nullptr);
            }

            // What the engine does in one time hit. Returns the outputs for that time.
            std::vector<double> Step(SimulationBlockNgspice& block, double time, const std::vector<double>& inputs)
            {
                block.ComputeOutputsOfBlock(block.GetSampleTime(), time);
                for (std::size_t i = 0; i < inputs.size(); i++)
                {
                    block.GetInputPorts()[i]->SetValue(std::make_shared<SignalValue<double>>(inputs[i]));
                }
                block.UpdateStates(block.GetSampleTime(), time);
                std::vector<double> outputs;
                for (const auto& port : block.GetOutputPorts())
                {
                    outputs.push_back(port->GetValue()->TryCastToTyped<double>()->GetPayload());
                }
                return outputs;
            }

            void ExpectError(const std::string& message, const std::function<void()>& function)
            {
                try
                {
                    function();
                    ADD_FAILURE() << "There was no error, expected: " << message;
                }
                catch (const std::exception& e)
                {
                    EXPECT_NE(std::string(e.what()).find(message), std::string::npos) << e.what();
                }
            }
    };
}

// The input is held between samples, so the exact solution is y[k + 1] = a y[k] + (1 - a) u[k]
TEST_F(Ngspice, RcCircuitWithChangingInput)
{
    for (const double period : {1e-3, 1e-4, 0.7e-3})
    {
        auto block = this->CreateBlock(GetNetlistPath("rc"), {"Vdrive"}, {"v(out)", "i(Vdrive)", "V(in)"}, period);
        const double a = std::exp(-period / 1e-3);
        double expected = 0.0;
        double previousInput = 0.0;
        for (int k = 0; k <= 20; k++)
        {
            const double input = k % 5 < 3 ? 1.0 + k : -2.0;
            const auto outputs = this->Step(*block, k * period, {input});
            EXPECT_NEAR(outputs[0], expected, 2e-3) << "sample " << k << " of " << period;
            EXPECT_NEAR(outputs[1], (expected - previousInput) / 1e3, 2e-6) << "sample " << k << " of " << period;
            EXPECT_NEAR(outputs[2], previousInput, 1e-9) << "sample " << k << " of " << period;
            expected = a * expected + (1 - a) * input;
            previousInput = input;
        }
    }
}

TEST_F(Ngspice, InitialConditions)
{
    auto block = this->CreateBlock(GetNetlistPath("initial_conditions"), {"Vdrive"}, {"v(out)", "v(in)"});
    for (int k = 0; k <= 10; k++)
    {
        const auto outputs = this->Step(*block, k * 1e-3, {1.0});
        EXPECT_NEAR(outputs[0], 1 + 3 * std::exp(-k), k == 0 ? 1e-4 : 2e-3) << "sample " << k;
        EXPECT_NEAR(outputs[1], k == 0 ? 0 : 1, 1e-9) << "sample " << k;
    }
}

TEST_F(Ngspice, UnderdampedCircuit)
{
    auto block = this->CreateBlock(GetNetlistPath("rlc"), {"vdrive"}, {"v(out)", "l1#branch"}, 0.5e-3);
    const double damping = 100;
    const double frequency = std::sqrt(1000.0 * 1000.0 - damping * damping);
    for (int k = 0; k <= 40; k++)
    {
        const double time = k * 0.5e-3;
        const auto outputs = this->Step(*block, time, {5.0});
        const double envelope = std::exp(-damping * time);
        EXPECT_NEAR(outputs[0], 5 * (1 - envelope * (std::cos(frequency * time) + damping / frequency * std::sin(frequency * time))), 1e-2) << "at " << time;
        EXPECT_NEAR(outputs[1], 5 / 0.01 / frequency * envelope * std::sin(frequency * time), 1e-3) << "at " << time;
    }
}

TEST_F(Ngspice, CurrentSourceAndInternalSources)
{
    auto block = this->CreateBlock(GetNetlistPath("load"), {"Iload"}, {"v(out)"});
    const double conductance = 1.0 / 2 + 1.0 / 1000;
    EXPECT_NEAR(this->Step(*block, 0, {1.0})[0], 5 / conductance, 1e-6); // The operating point, without external sources
    EXPECT_NEAR(this->Step(*block, 1e-3, {2.0})[0], (5 - 1) / conductance, 1e-3);
    EXPECT_NEAR(this->Step(*block, 2e-3, {0.0})[0], (5 - 2) / conductance, 1e-3);
}

TEST_F(Ngspice, NonlinearCircuit)
{
    auto block = this->CreateBlock(GetNetlistPath("rectifier"), {"Vdrive"}, {"v(out)"});
    const std::vector<double> inputs = {5, -5, 10, 0};
    this->Step(*block, 0, {inputs[0]});
    for (std::size_t k = 1; k < inputs.size(); k++)
    {
        const double output = this->Step(*block, k * 1e-3, {inputs[k]})[0];
        if (inputs[k - 1] < 0)
        {
            EXPECT_NEAR(output, 0, 1e-6);
            continue;
        }
        // The same current in the resistor and in the diode
        const double thermalVoltage = 1.380649e-23 * 300.15 / 1.602176634e-19;
        EXPECT_NEAR(output / 1e3 / (1e-14 * std::exp((inputs[k - 1] - output) / thermalVoltage)), 1, 2e-2);
    }
}

TEST_F(Ngspice, SeveralBlocksAreIndependent)
{
    auto first = this->CreateBlock(GetNetlistPath("rc"), {"Vdrive"}, {"v(out)"});
    auto second = this->CreateBlock(GetNetlistPath("rc"), {"Vdrive"}, {"v(out)"});
    auto third = this->CreateBlock(GetNetlistPath("load"), {"Iload"}, {"v(out)"});
    this->Step(*first, 0, {1.0});
    this->Step(*second, 0, {-3.0});
    EXPECT_NEAR(this->Step(*third, 0, {0.0})[0], 5 / 0.501, 1e-6);
    const double response = 1 - std::exp(-1);
    EXPECT_NEAR(this->Step(*first, 1e-3, {1.0})[0], response, 1e-3);
    first.reset();
    EXPECT_NEAR(this->Step(*second, 1e-3, {-3.0})[0], -3 * response, 2e-3);
    EXPECT_NEAR(this->Step(*second, 2e-3, {-3.0})[0], -3 * (1 - std::exp(-2)), 2e-3);
}

TEST_F(Ngspice, SimulationThatDoesNotStartAtZero)
{
    auto block = this->CreateBlock(GetNetlistPath("rc"), {"Vdrive"}, {"v(out)"});
    this->Step(*block, 100, {1.0});
    EXPECT_NEAR(this->Step(*block, 100.001, {1.0})[0], 1 - std::exp(-1), 1e-3);
}

TEST_F(Ngspice, RepeatedAndMinorStepsDoNotAdvance)
{
    auto block = this->CreateBlock(GetNetlistPath("rc"), {"Vdrive"}, {"v(out)"});
    this->Step(*block, 0, {1.0});
    const double first = this->Step(*block, 1e-3, {1.0})[0];
    EXPECT_EQ(this->Step(*block, 1e-3, {1.0})[0], first);
    this->ExpectError("cannot go back in time", [&] { this->Step(*block, 0, {1.0}); });
}

TEST_F(Ngspice, NetlistPathWithSpacesAndInclude)
{
    const auto directory = std::filesystem::temp_directory_path() / ("pysyslink ngspice " + std::to_string(::getpid()));
    std::filesystem::create_directories(directory);
    std::ofstream(directory / "circuit.cir") << "Title\n.include filter.inc\nVdrive in 0 dc 0 external\n.tran 1m 20m\n.end\n";
    std::ofstream(directory / "filter.inc") << "R1 in out 1k\nC1 out 0 1u\n";
    {
        auto block = this->CreateBlock((directory / "circuit.cir").string(), {"Vdrive"}, {"v(out)"});
        this->Step(*block, 0, {1.0});
        EXPECT_NEAR(this->Step(*block, 1e-3, {1.0})[0], 1 - std::exp(-1), 5e-3);
    }
    std::filesystem::remove_all(directory);
}

TEST_F(Ngspice, StopTimeOfTheAnalysis)
{
    auto block = this->CreateBlock(GetNetlistPath("rc"), {"Vdrive"}, {"v(out)"});
    for (int k = 0; k <= 20; k++)
    {
        this->Step(*block, k * 1e-3, {1.0}); // The last one is the stop time of .tran
    }
    this->ExpectError("The stop time of the .tran analysis must cover the simulation", [&] { this->Step(*block, 21e-3, {1.0}); });
}

TEST_F(Ngspice, ConfigurationErrors)
{
    const auto rc = GetNetlistPath("rc");
    this->ExpectError("Could not read the netlist", [&] { this->CreateBlock("missing.cir", {}, {}); });
    this->ExpectError("must be voltage (V...) or current (I...) sources", [&] { this->CreateBlock(rc, {"R1"}, {}); });
    this->ExpectError("is repeated", [&] { this->CreateBlock(rc, {"Vdrive", "vdrive"}, {}); });
    this->ExpectError("SampleTime must be", [&] { this->CreateBlock(rc, {"Vdrive"}, {}, 0.0); });

    auto wrongOutput = this->CreateBlock(rc, {"Vdrive"}, {"v(missing)"});
    this->ExpectError("The output v(missing) is not in the simulation, that has: in, out, time, vdrive#branch", [&] { this->Step(*wrongOutput, 0, {0.0}); });
    auto missingInput = this->CreateBlock(rc, {}, {"v(out)"});
    this->ExpectError("The external source vdrive is not in InputSources", [&] { this->Step(*missingInput, 0, {}); });
}

TEST_F(Ngspice, NetlistErrors)
{
    const auto path = std::filesystem::temp_directory_path() / ("pysyslink_ngspice_test_" + std::to_string(::getpid()) + ".cir");
    auto check = [&](const std::string& content, const std::string& message) {
        std::ofstream(path) << content;
        this->ExpectError(message, [&] {
            auto block = this->CreateBlock(path.string(), {}, {"v(a)"});
            this->Step(*block, 0, {});
            this->Step(*block, 1e-3, {});
        });
    };
    check("Title\nR1 a 0 1\nV1 a 0 1\n.end\n", "must have a .tran analysis");
    check("Title\nR1 a 0 1\nV1 a 0 1\n.tran 1m 20m\n.control\nrun\n.endc\n.end\n", ".control section");
    check("Title\nR1 a 0 1\nV1 a 0 1\n.tran 1m 20m 5m\n.end\n", "start time of the .tran analysis must be 0");
    check("Title\nR1 a 0 {missing}\nV1 a 0 1\n.tran 1m 20m\n.end\n", "ngspice"); // The error of ngspice depends on its version
    std::filesystem::remove(path);
}

TEST_F(Ngspice, LibraryErrors)
{
    this->ExpectError("Could not load the ngspice library: missing/libngspice.so", [] { NgspiceApi("missing/libngspice.so"); });
    this->ExpectError("does not have the function ngSpice_Init", [] { NgspiceApi(LIBRARY_WITHOUT_NGSPICE); });
}
