#include "EzDox.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL " << __LINE__ << ": " #x "\n"; ++failures; } } while(0)

static void write(const fs::path &p, const std::string &s) {
  fs::create_directories(p.parent_path());
  std::ofstream(p) << s;
}

int main() {
  auto tmp = fs::temp_directory_path() / ("ezdox-tests-" + std::to_string(::getpid()));
  fs::remove_all(tmp);
  fs::create_directories(tmp);

  CHECK(ezdox::version().find("EZDox") != std::string::npos);
  auto p = ezdox::resolve_paths(tmp/"home");
  CHECK(p.home == tmp/"home");
  CHECK(p.bundles == tmp/"home"/"bundles");
  CHECK(p.cache == tmp/"home"/"cache");

  auto c = ezdox::default_config();
  CHECK(c.project == "EZDox Project");
  CHECK(!c.sources.empty());
  CHECK(c.targets.front() == "HTML");
  CHECK(c.markups.front() == "Markdown");
  CHECK(ezdox::validate_config(c).empty());
  CHECK(ezdox::config_key(c, "project") == c.project);
  CHECK(ezdox::config_key(c, "targets").find("HTML") != std::string::npos);

  c.project = "T"; c.version = "1";
  c.sources = std::vector<fs::path>{tmp/"src"};
  c.includes = std::vector<fs::path>{tmp/"include"};
  c.excludes = std::vector<fs::path>{tmp/"build"};
  c.commands["hello"] = "true";
  c.commands["echo"] = "echo ok";
  c.pipelines["pipe"] = {"hello", "echo"};
  c.environment["EZDOX_TEST_ENV"] = "1";
  fs::create_directories(c.sources.front());
  write(c.sources.front()/"a.cpp", "/// @brief A @param x value @return ax @see b\nint a(int x);\n/**\n * @return value\n * block text @ref a\n */\nint b();\nint c; /**< @brief trailing field */\n");
  ezdox::write_config(c, tmp/"EZDox.yaml", "yaml");
  auto cy = ezdox::load_config(tmp/"EZDox.yaml");
  CHECK(cy.project == "T");
  CHECK(cy.version == "1");
  CHECK(!cy.sources.empty());
  CHECK(!ezdox::dump_config(cy, "json").empty());
  ezdox::write_config(c, tmp/"EZDox.json", "json");
  CHECK(ezdox::load_config(tmp/"EZDox.json").project == "T");

  auto cmds = ezdox::load_doxygen_commands();
  CHECK(!cmds.empty());
  auto spell = ezdox::command_spellings(cmds);
  CHECK(spell.contains("@brief") || spell.contains("\\brief"));
  auto items = ezdox::scan_sources(c.sources, {}, spell);
  CHECK(items.size() == 3);
  CHECK(items[0].brief == "A");
  CHECK(!items[0].commands.empty());
  CHECK(items[0].symbol == "a");
  CHECK(items[0].kind == "function");
  CHECK(items[0].brief == "A");
  CHECK(items[0].params["x"] == "value");
  CHECK(items[0].returns == "ax");
  CHECK(!items[0].references.empty());
  CHECK(items[0].declaration.find("int a") != std::string::npos);
  auto returns = ezdox::scan_sources_filtered(c.sources, {}, spell, "@return");
  CHECK(returns.size() == 2);
  auto block_return = returns.size() > 1 ? returns[1] : returns[0];
  CHECK(block_return.text.find("block text") != std::string::npos);
  CHECK(block_return.returns == "value");
  CHECK(!block_return.references.empty());
  CHECK(ezdox::scan_sources_filtered(c.sources, {}, spell, "@brief", {"**/*.cpp"}).size() >= 2);
  CHECK(ezdox::scan_sources(std::vector<fs::path>{tmp/"missing"}, {}, spell).empty());
  CHECK(ezdox::scan_sources(c.sources, std::vector<fs::path>{tmp/"src"}, spell).empty());

  ezdox::DocumentModel model{c, items};
  CHECK(ezdox::apply_markup("Markdown", model).find("# T") != std::string::npos);
  CHECK(ezdox::apply_markup("Docbook", model).find("<article>") != std::string::npos);
  CHECK(ezdox::apply_markup("ReStructuredText", model).find("T\n=") != std::string::npos);
  CHECK(ezdox::apply_markup("XWiki", model).find("= T") != std::string::npos);

  ezdox::render_target("HTML", model, tmp/"out-html");
  CHECK(fs::exists(tmp/"out-html"/"index.html"));
  CHECK(ezdox::apply_markup("Markdown", model).find("](#b)") != std::string::npos);
  CHECK(ezdox::apply_markup("Markdown", model).find("Parameters") != std::string::npos);
  CHECK(ezdox::apply_markup("Docbook", model).find("<parameter") != std::string::npos);
  ezdox::render_target("XML", model, tmp/"out-xml");
  CHECK(fs::exists(tmp/"out-xml"/"index.xml"));
  ezdox::render_target("LaTeX", model, tmp/"out-tex");
  CHECK(fs::exists(tmp/"out-tex"/"manual.tex"));
  ezdox::render_target("Manpage", model, tmp/"out-man");
  CHECK(fs::exists(tmp/"out-man"/"ezdox.1"));
  ezdox::generate(c, tmp/"gen");
  CHECK(fs::exists(tmp/"gen"/"html"/"index.html"));

  // Bundle build/install/inspect are stubbed out (no zip backend): they must throw,
  // while list/remove still operate on the bundles directory directly.
  write(tmp/"bundle-src"/"file.txt", "data");
  bool threw = false;
  try { ezdox::build_bundle(tmp/"bundle-src", tmp/"bundle.ezb", "b", "1", "d"); } catch (const std::exception &) { threw = true; }
  CHECK(threw);
  threw = false;
  try { ezdox::inspect_bundle(tmp/"bundle.ezb"); } catch (const std::exception &) { threw = true; }
  CHECK(threw);
  threw = false;
  try { ezdox::install_bundle(tmp/"bundle.ezb", tmp/"home", true); } catch (const std::exception &) { threw = true; }
  CHECK(threw);
  CHECK(ezdox::list_bundles(tmp/"home").empty());
  ezdox::remove_bundle("bundle", tmp/"home");
  CHECK(ezdox::list_bundles(tmp/"home").empty());

  CHECK(ezdox::run_named(c, "hello", true) == 0);
  ezdox::RunOptions ro; ro.dry_run = true; ro.environment["A"] = "B"; ro.timeout_seconds = 2;
  CHECK(ezdox::run_named(c, "pipe", ro) == 0);
  ezdox::copy_install(tmp/"gen", tmp/"installed", false);
  CHECK(fs::exists(tmp/"installed"/"html"/"index.html") || fs::exists(tmp/"installed"/"gen"/"html"/"index.html"));
  ezdox::copy_install(tmp/"gen", tmp/"linked-docs", false, "symlink");
  CHECK(fs::exists(tmp/"linked-docs"));

  fs::remove_all(tmp);
  if (failures) return 1;
  std::cout << "ezdox unit checks passed\n";
  return 0;
}
