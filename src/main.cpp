#include "rfcli/cli/args.hpp"
#include "rfcli/cli/color.hpp"
#include "rfcli/cli/commands.hpp"
#include "rfcli/cli/parsers.hpp"
#include "rfcli/clock_controller.hpp"
#include "rfcli/config.hpp"
#include "rfcli/rfdc_controller.hpp"

#include <exception>
#include <optional>
#include <print>
#include <string>
#include <utility>

namespace
{
using namespace rfcli::cli;
} // namespace

int main(int argc, char** argv)
{
  auto [args, json_output, force_no_color] = preprocess_args(argc, argv);

  color_t clr{use_color(force_no_color)};

  auto parsers = build_parsers();
  auto& program = *parsers.program;

  try
  {
    program.parse_args(args);
  }
  catch (const std::exception& e)
  {
    fail(e.what());
  }

  std::optional<std::string> explicit_cfg;
  if (program.is_used("--config"))
  {
    explicit_cfg = program.get<std::string>("--config");
  }
  auto cfg_res = rfcli::load_default_config(explicit_cfg);
  if (not cfg_res)
  {
    fail("failed to load configuration: " + cfg_res.error());
  }
  rfcli::app_config_t cfg = std::move(cfg_res->config);
  const std::string resolved_config_path = cfg_res->source_path.string();

  try
  {
    if (program.is_subcommand_used("check"))
    {
      return cmd_check(parsers, cfg, clr, json_output);
    }
    else if (program.is_subcommand_used("apply"))
    {
      return cmd_apply(parsers, cfg, resolved_config_path, json_output);
    }
    else if (program.is_subcommand_used("config"))
    {
      return cmd_config(parsers, cfg, resolved_config_path, clr, json_output);
    }
    else if (program.is_subcommand_used("clock"))
    {
      return cmd_clock(parsers, cfg, resolved_config_path, clr, json_output);
    }
    else if (program.is_subcommand_used("dc"))
    {
      return cmd_dc(parsers, cfg, resolved_config_path, clr, json_output);
    }
    else
    {
      std::print("{}", program.help().str());
      return 1;
    }
  }
  catch (const rfcli::rfclk_error_t& e)
  {
    std::println(stderr, "error: {}", e.what());
    return 1;
  }
  catch (const rfcli::rfdc_error_t& e)
  {
    std::println(stderr, "error: {}", e.what());
    return 1;
  }
  catch (const std::exception& e)
  {
    std::println(stderr, "error: {}", e.what());
    return 1;
  }
}
