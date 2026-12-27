#include <PySysLinkBase/IBlockFactory.h>

#include "BlockFactoryNgspice.h"
#include <PySysLinkBase/Logging.h>

extern "C" void RegisterBlockFactories(
    std::map<std::string, std::shared_ptr<PySysLinkBase::IBlockFactory>>& registry,
    std::map<std::string, PySysLinkBase::ConfigurationValue>)
{
    registry["Ngspice"] =
        std::make_shared<BlockTypeSupports::NgspiceSupport::BlockFactoryNgspice>(
            std::map<std::string, PySysLinkBase::ConfigurationValue>{});
}


PSL_DEFINE_PLUGIN_LOGGER("plugin/ngspice");
