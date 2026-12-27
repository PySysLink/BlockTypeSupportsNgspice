#ifndef BLOCK_TYPE_SUPPORTS_NGSPICE_SIMULATION_BLOCK_H
#define BLOCK_TYPE_SUPPORTS_NGSPICE_SIMULATION_BLOCK_H

#include <PySysLinkBase/ConfigurationValue.h>
#include <PySysLinkBase/IBlockEventsHandler.h>
#include <PySysLinkBase/ISimulationBlock.h>
#include <PySysLinkBase/PortsAndSignalValues/InputPort.h>
#include <PySysLinkBase/PortsAndSignalValues/OutputPort.h>
#include <PySysLinkBase/PortsAndSignalValues/SignalValue.h>
#include <PySysLinkBase/SampleTime.h>

#include <cmath>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include "NgspiceSession.h"

namespace BlockTypeSupports::NgspiceSupport
{
    // Discrete block. The circuit is simulated from one time hit to the next one at the beginning of the next one, with the
    // inputs of the first one held. So the outputs are always the ones for the current time.
    class SimulationBlockNgspice : public PySysLinkBase::ISimulationBlock
    {
    private:
        std::vector<std::shared_ptr<PySysLinkBase::InputPort>> inputPorts;
        std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> outputPorts;
        std::unique_ptr<NgspiceSession> session;
        std::shared_ptr<PySysLinkBase::SampleTime> sampleTime;

        std::vector<double> inputs;
        bool isStarted = false;
        double startTime = 0.0;
        double lastTime = 0.0;

        static std::vector<std::string> GetNames(const std::map<std::string, PySysLinkBase::ConfigurationValue>& configuration, const std::string& key)
        {
            if (configuration.find(key) == configuration.end())
            {
                return {};
            }
            return PySysLinkBase::ConfigurationValueManager::TryGetConfigurationValue<std::vector<std::string>>(key, configuration);
        }

        static std::shared_ptr<PySysLinkBase::SampleTime> CreateSampleTime(double period)
        {
            if (period == -1.0)
            {
                return std::make_shared<PySysLinkBase::SampleTime>(PySysLinkBase::SampleTimeType::inherited, std::vector<PySysLinkBase::SampleTimeType>{PySysLinkBase::SampleTimeType::discrete});
            }
            if (!std::isfinite(period) || period <= 0.0)
            {
                throw std::invalid_argument("SampleTime must be greater than 0 or equal to -1 for inherited sample time.");
            }
            return std::make_shared<PySysLinkBase::SampleTime>(PySysLinkBase::SampleTimeType::discrete, period);
        }

        void SetOutputs(const std::vector<double>& values)
        {
            for (std::size_t i = 0; i < this->outputPorts.size(); i++)
            {
                this->outputPorts[i]->SetValue(std::make_shared<PySysLinkBase::SignalValue<double>>(values[i]));
            }
        }

    public:
        SimulationBlockNgspice(std::map<std::string, PySysLinkBase::ConfigurationValue> configuration, std::shared_ptr<PySysLinkBase::IBlockEventsHandler> eventHandler)
            : ISimulationBlock(configuration, eventHandler)
        {
            using PySysLinkBase::ConfigurationValueManager;
            const auto inputSources = GetNames(configuration, "InputSources");
            const auto outputVectors = GetNames(configuration, "OutputVectors");
            for (std::size_t i = 0; i < inputSources.size(); i++)
            {
                this->inputPorts.push_back(std::make_shared<PySysLinkBase::InputPort>(false, std::make_shared<PySysLinkBase::SignalValue<double>>(0.0)));
            }
            for (std::size_t i = 0; i < outputVectors.size(); i++)
            {
                this->outputPorts.push_back(std::make_shared<PySysLinkBase::OutputPort>(std::make_shared<PySysLinkBase::SignalValue<double>>(0.0)));
            }
            this->inputs.resize(inputSources.size(), 0.0);

            this->sampleTime = CreateSampleTime(ConfigurationValueManager::TryGetConfigurationValue<double>("SampleTime", configuration));
            const auto libraryPath = configuration.count("NgspiceLibraryPath") ? ConfigurationValueManager::TryGetConfigurationValue<std::string>("NgspiceLibraryPath", configuration) : "";
            this->session = std::make_unique<NgspiceSession>(libraryPath, ConfigurationValueManager::TryGetConfigurationValue<std::string>("NetlistPath", configuration), inputSources, outputVectors);
        }

        const std::shared_ptr<PySysLinkBase::SampleTime> GetSampleTime() const override { return this->sampleTime; }
        void SetSampleTime(std::shared_ptr<PySysLinkBase::SampleTime> sampleTime) override { this->sampleTime = sampleTime; }
        std::vector<std::shared_ptr<PySysLinkBase::InputPort>> GetInputPorts() const override { return this->inputPorts; }
        const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> GetOutputPorts() const override { return this->outputPorts; }

        const std::vector<std::shared_ptr<PySysLinkBase::OutputPort>> _ComputeOutputsOfBlock(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime, bool isMinorStep) override
        {
            if (!this->isStarted)
            {
                this->startTime = currentTime; // The time of the circuit always starts at 0
                this->isStarted = true;
                this->SetOutputs(this->session->Start());
            }
            else if (currentTime > this->lastTime)
            {
                this->SetOutputs(this->session->AdvanceTo(currentTime - this->startTime, this->inputs));
            }
            else if (currentTime < this->lastTime)
            {
                throw std::runtime_error("A ngspice block cannot go back in time");
            }
            this->lastTime = currentTime;
            return this->outputPorts;
        }

        void UpdateStates(const std::shared_ptr<PySysLinkBase::SampleTime> sampleTime, double currentTime) override
        {
            for (std::size_t i = 0; i < this->inputPorts.size(); i++)
            {
                this->inputs[i] = this->inputPorts[i]->GetValue()->TryCastToTyped<double>()->GetPayload();
                if (!std::isfinite(this->inputs[i]))
                {
                    throw std::runtime_error("The input " + std::to_string(i) + " of the ngspice block " + this->GetName() + " is not a finite number");
                }
            }
        }

        bool _TryUpdateConfigurationValue(std::string keyName, PySysLinkBase::ConfigurationValue value) override
        {
            return false;
        }
    };
} // namespace BlockTypeSupports::NgspiceSupport

#endif /* BLOCK_TYPE_SUPPORTS_NGSPICE_SIMULATION_BLOCK_H */
