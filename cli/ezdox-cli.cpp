#include "EzDox.hpp"

#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// Minimal hand-rolled CLI argument parser, replacing the removed Klyspec dependency.
// Supports named commands with repeatable options and boolean flags, matching the
// contract the rest of this file relies on (ParseResult.values / .positionals / .ok /
// .diagnostics, consumed by the opt()/has()/vals()/kvs() helpers below).
namespace cliargs {
struct Command { std::string name; };
struct ArgumentSpec {
  std::string id;
  std::vector<std::string> names;
  bool is_flag = false;
  bool required = false;
};
struct ParseResult {
  std::map<std::string, std::vector<std::string>> values;
  std::vector<std::string> positionals;
  bool ok = true;
  std::vector<std::string> diagnostics;
};
struct Registry {
  std::map<std::string, std::vector<ArgumentSpec>> commands;
  void register_command(const Command &cmd) { commands[cmd.name]; }
  void register_argument(const std::string &cmd, const ArgumentSpec &arg) { commands[cmd].push_back(arg); }
};

ParseResult parse(const Registry &reg, const std::string &cmd, const std::vector<std::string> &args) {
  ParseResult result;
  auto it = reg.commands.find(cmd);
  if (it == reg.commands.end()) {
    result.ok = false;
    result.diagnostics.push_back("unknown command: " + cmd);
    return result;
  }
  std::map<std::string, const ArgumentSpec *> by_name;
  for (const auto &arg : it->second) for (const auto &name : arg.names) by_name[name] = &arg;

  bool positionals_only = false;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string &token = args[i];
    if (positionals_only) { result.positionals.push_back(token); continue; }
    if (token == "--") { positionals_only = true; continue; }
    if (token.size() >= 2 && token[0] == '-') {
      // Keep the leading dashes: by_name is keyed on the full option form
      // ("--dir", "-p", ...), so the lookup must use the token verbatim.
      std::string name = token, inline_value;
      bool has_inline = false;
      if (auto eq = token.find('='); eq != std::string::npos) { name = token.substr(0, eq); inline_value = token.substr(eq + 1); has_inline = true; }
      auto found = by_name.find(name);
      if (found == by_name.end()) { result.ok = false; result.diagnostics.push_back("unknown option: " + token); continue; }
      const ArgumentSpec *spec = found->second;
      if (spec->is_flag) {
        result.values[spec->id].push_back(has_inline ? inline_value : "");
      } else {
        std::string value;
        if (has_inline) value = inline_value;
        else if (i + 1 < args.size()) value = args[++i];
        else { result.ok = false; result.diagnostics.push_back("option requires a value: " + token); continue; }
        result.values[spec->id].push_back(value);
      }
    } else {
      result.positionals.push_back(token);
    }
  }
  for (const auto &arg : it->second)
    if (arg.required && !result.values.contains(arg.id)) {
      result.ok = false;
      result.diagnostics.push_back("missing required option: " + (arg.names.empty() ? arg.id : arg.names.front()));
    }
  return result;
}
} // namespace cliargs

namespace {
using PR = cliargs::ParseResult;

std::string opt(const PR &result, const std::string &key, const std::string &fallback = {}) {
  auto it = result.values.find(key);
  return it == result.values.end() || it->second.empty() ? fallback : it->second.back();
}

bool has(const PR &result, const std::string &key) {
  return result.values.contains(key);
}

std::vector<std::string> vals(const PR &result, const std::string &key) {
  auto it = result.values.find(key);
  return it == result.values.end() ? std::vector<std::string>{} : it->second;
}

std::vector<fs::path> to_paths(const std::vector<std::string> &values) {
  std::vector<fs::path> out;
  out.reserve(values.size());
  for (const auto &value : values) out.emplace_back(value);
  return out;
}

std::map<std::string, std::string> kvs(const PR &result, const std::string &id) {
  std::map<std::string, std::string> out;
  for (const auto &entry : vals(result, id)) {
    auto split = entry.find('=');
    if (split != std::string::npos) out.emplace(entry.substr(0, split), entry.substr(split + 1));
  }
  return out;
}

std::optional<unsigned> parse_timeout(const std::string &text) {
  if (text.empty()) return std::nullopt;
  unsigned value = 0;
  for (char ch : text) {
    if (std::isdigit(static_cast<unsigned char>(ch))) value = value * 10u + static_cast<unsigned>(ch - '0');
  }
  if (value == 0) return std::nullopt;
  if (text.ends_with("ms")) return std::max(1u, value / 1000u);
  if (text.ends_with('m')) return value * 60u;
  return value;
}

std::string json_escape(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char ch : text) {
    switch (ch) {
      case '\\': out += "\\\\"; break;
      case '"': out += "\\\""; break;
      case '\n': out += "\\n"; break;
      default: out.push_back(ch); break;
    }
  }
  return out;
}

fs::path repo_path(const fs::path &relative) {
  const fs::path cwd = fs::current_path();
  for (fs::path probe = cwd; !probe.empty(); probe = probe.parent_path()) {
    if (fs::exists(probe / "AGENTS.md") && fs::exists(probe / "manifests")) return probe / relative;
    if (probe == probe.root_path()) break;
  }
  return relative;
}

cliargs::ArgumentSpec make_flag(std::string id, std::vector<std::string> names) {
  return cliargs::ArgumentSpec{std::move(id), std::move(names), true, false};
}

cliargs::ArgumentSpec make_option(std::string id, std::vector<std::string> names, bool required = false) {
  return cliargs::ArgumentSpec{std::move(id), std::move(names), false, required};
}

cliargs::Registry build_registry() {
  cliargs::Registry registry;
  auto add_command = [&](const std::string &name, std::initializer_list<cliargs::ArgumentSpec> args) {
    registry.register_command({name});
    for (const auto &arg : args) registry.register_argument(name, arg);
  };

  const auto global_config = make_option("config", {"-C", "--config"});
  const auto global_home = make_option("home", {"-H", "--home"});
  const auto global_help = make_flag("help", {"-h", "--help"});
  const auto global_version = make_flag("version", {"--version"});
  const auto global_dry_run = make_flag("dry-run", {"--dry-run"});

  add_command("help", {global_help, global_version});
  add_command("version", {make_flag("long", {"--long"}), global_help});
  add_command("paths", {global_home, make_flag("all", {"--all"}), make_flag("home-path", {"--home"}), make_flag("bundles", {"--bundles"}), make_flag("markups", {"--markups"}), make_flag("targets", {"--targets"}), make_flag("cache", {"--cache"}), make_flag("config-path", {"--config"}), global_help});
  add_command("doctor", {make_flag("fix", {"--fix"}), global_help});

  add_command("config-scaffold", {
    make_option("format", {"-f", "--format"}),
    make_option("out", {"-o", "--out"}, true),
    make_option("project", {"-p", "--project"}),
    make_option("project-version", {"-V", "--project-version"}),
    make_option("source", {"-S", "--source"}),
    make_option("include", {"-I", "--include"}),
    make_option("exclude", {"-E", "--exclude"}),
    make_option("targets", {"-t", "--targets"}),
    make_option("markups", {"-m", "--markups"}),
    make_flag("with-commands", {"--with-commands"}),
    make_flag("with-pipelines", {"--with-pipelines"}),
    make_flag("overwrite", {"--overwrite"}),
    make_flag("yes", {"-y", "--yes"}),
    global_help
  });
  add_command("config-validate", {global_config, make_flag("json", {"--json"}), global_help});
  add_command("config-print", {global_config, make_option("key", {"--key"}), global_help});
  add_command("config-run", {global_config, make_option("name", {"-n", "--name"}, true), make_option("env", {"-e", "--env"}), make_option("workdir", {"-w", "--workdir"}), make_option("timeout", {"-t", "--timeout"}), global_dry_run, global_help});

  add_command("bundle-build", {
    make_option("source", {"-s", "--source"}, true),
    make_option("output", {"-o", "--output"}, true),
    make_option("name", {"-n", "--name"}),
    make_option("version", {"-V", "--version"}),
    make_option("description", {"-d", "--description"}),
    global_help
  });
  add_command("bundle-install", {make_option("bundle", {"-b", "--bundle"}, true), global_home, make_flag("force", {"--force"}), make_flag("replace", {"--replace"}), global_help});
  add_command("bundle-list", {global_home, make_flag("long", {"--long"}), global_help});
  add_command("bundle-remove", {make_option("name", {"-n", "--name"}, true), global_home, make_flag("yes", {"-y", "--yes"}), global_help});
  add_command("bundle-inspect", {make_option("bundle", {"-b", "--bundle"}, true), make_flag("json", {"--json"}), global_help});

  add_command("find", {
    make_option("source", {"-S", "--source"}, true),
    make_option("exclude", {"-E", "--exclude"}),
    make_option("glob", {"-g", "--glob"}),
    make_option("command", {"-c", "--command"}),
    make_flag("json", {"-J", "--json"}),
    make_flag("summary", {"--summary"}),
    make_flag("count", {"--count"}),
    global_help
  });

  add_command("generate", {
    global_config,
    make_option("source", {"-S", "--source"}),
    make_option("include", {"-I", "--include"}),
    make_option("exclude", {"-E", "--exclude"}),
    make_option("output", {"-O", "--output"}),
    make_option("targets", {"-t", "--targets"}),
    make_option("markups", {"-m", "--markups"}),
    make_option("template", {"--template"}),
    make_flag("clean", {"--clean"}),
    make_flag("profile", {"--profile"}),
    global_help
  });

  add_command("install", {
    make_option("output", {"-O", "--output"}, true),
    make_option("dest", {"-d", "--dest"}, true),
    make_option("mode", {"--mode"}),
    make_flag("update", {"-u", "--update"}),
    global_help
  });

  add_command("run", {global_config, make_option("name", {"-n", "--name"}, true), make_option("env", {"-e", "--env"}), make_option("workdir", {"-w", "--workdir"}), make_option("timeout", {"-t", "--timeout"}), global_dry_run, global_help});

  add_command("scaffold", {
    make_option("dir", {"--dir"}, true),
    make_option("manifest", {"--manifest"}),
    make_flag("features", {"--features"}),
    make_option("project", {"-p", "--project"}),
    make_option("project-version", {"-V", "--project-version"}),
    make_flag("overwrite", {"--overwrite"}),
    make_flag("yes", {"-y", "--yes"}),
    global_help
  });
  return registry;
}

void print_help(std::string_view command = {}) {
  if (command.empty()) {
    std::cout << "ezdox-cli <command> [options]\n"
              << "commands: bundle config doctor find generate help install paths run scaffold version\n";
    return;
  }
  std::cout << "ezdox-cli " << command << " [options]\n";
}

} // namespace

int main(int argc, char **argv) {
  try {
    if (argc < 2) {
      print_help();
      return 0;
    }

    std::string cmd = argv[1];
    int start = 2;
    if ((cmd == "config" || cmd == "bundle") && argc >= 3) {
      cmd += "-" + std::string(argv[2]);
      start = 3;
    }
    if (cmd == "--version") cmd = "version";
    if (cmd == "-h" || cmd == "--help") cmd = "help";

    std::vector<std::string> args;
    for (int index = start; index < argc; ++index) args.emplace_back(argv[index]);

    auto registry = build_registry();
    auto parsed = cliargs::parse(registry, cmd, args);
    if (!parsed.ok) {
      for (const auto &diagnostic : parsed.diagnostics) std::cerr << diagnostic << "\n";
      return 3;
    }
    if (has(parsed, "help")) {
      print_help(cmd == "help" && !parsed.positionals.empty() ? parsed.positionals.front() : cmd);
      return 0;
    }
    if (has(parsed, "version") || cmd == "version") {
      std::cout << ezdox::version() << "\n";
      if (cmd == "version" && has(parsed, "long")) std::cout << "home: " << ezdox::resolve_paths().home << "\n";
      return 0;
    }
    if (cmd == "help") {
      print_help(parsed.positionals.empty() ? std::string{} : parsed.positionals.front());
      return 0;
    }

    if (cmd == "paths") {
      auto resolved = ezdox::resolve_paths(opt(parsed, "home"));
      std::map<std::string, fs::path> path_map{{"home", resolved.home}, {"bundles", resolved.bundles}, {"markups", resolved.markups}, {"targets", resolved.targets}, {"cache", resolved.cache}, {"config", resolved.config}};
      bool printed = false;
      if (has(parsed, "home-path")) { std::cout << "home: " << resolved.home << "\n"; printed = true; }
      for (const auto &[key, value] : path_map) {
        if (key != "home" && key != "config" && has(parsed, key)) { std::cout << key << ": " << value << "\n"; printed = true; }
      }
      if (has(parsed, "config-path")) { std::cout << "config: " << resolved.config << "\n"; printed = true; }
      if (!printed || has(parsed, "all")) {
        for (const auto &[key, value] : path_map) std::cout << key << ": " << value << "\n";
      }
      return 0;
    }

    if (cmd == "config-scaffold") {
      ezdox::Config config = ezdox::default_config();
      config.project = opt(parsed, "project", config.project);
      config.version = opt(parsed, "project-version", config.version);
      if (!vals(parsed, "source").empty()) config.sources = to_paths(vals(parsed, "source"));
      config.includes = to_paths(vals(parsed, "include"));
      config.excludes = to_paths(vals(parsed, "exclude"));
      if (!vals(parsed, "targets").empty()) config.targets = vals(parsed, "targets");
      if (!vals(parsed, "markups").empty()) config.markups = vals(parsed, "markups");
      if (has(parsed, "with-commands")) config.commands["build"] = "ezdox-cli generate -C EZDox.yaml -O build/docs";
      if (has(parsed, "with-pipelines")) config.pipelines["publish"] = {"build", "echo publish"};
      auto out = fs::path(opt(parsed, "out"));
      if (out.empty()) throw std::runtime_error("--out required");
      if (fs::exists(out) && !(has(parsed, "overwrite") || has(parsed, "yes"))) throw std::runtime_error("output exists; use --overwrite");
      ezdox::write_config(config, out, opt(parsed, "format", "yaml"));
      std::cout << out << "\n";
      return 0;
    }

    if (cmd == "scaffold") {
      auto dir = fs::path(opt(parsed, "dir"));
      if (dir.empty()) throw std::runtime_error("--dir required");
      std::string manifest = opt(parsed, "manifest", "yaml");
      if (manifest != "yaml" && manifest != "json" && manifest != "yml")
        throw std::runtime_error("--manifest must be yaml or json");
      std::string fmt = (manifest == "json") ? "json" : "yaml";
      ezdox::Config config = ezdox::default_config();
      config.project = opt(parsed, "project", config.project);
      config.version = opt(parsed, "project-version", config.version);
      if (has(parsed, "features")) {
        config.commands["build"] = "ezdox-cli generate -C " + (dir / ("EZDox." + fmt)).string() + " -O build/docs";
        config.pipelines["publish"] = {"build", "echo publish"};
      }
      fs::create_directories(dir);
      auto out = dir / ("EZDox." + fmt);
      if (fs::exists(out) && !(has(parsed, "overwrite") || has(parsed, "yes")))
        throw std::runtime_error("output exists; use --overwrite");
      ezdox::write_config(config, out, fmt);
      std::cout << out << "\n";
      return 0;
    }

    if (cmd == "config-validate") {
      auto config = ezdox::load_config(opt(parsed, "config", ezdox::find_default_config().string()));
      auto errors = ezdox::validate_config(config);
      if (has(parsed, "json")) std::cout << "{\"errors\":" << errors.size() << "}\n";
      else for (const auto &error : errors) std::cout << error << "\n";
      return errors.empty() ? 0 : 2;
    }

    if (cmd == "config-print") {
      auto config = ezdox::load_config(opt(parsed, "config", ezdox::find_default_config().string()));
      auto key = opt(parsed, "key");
      std::cout << (key.empty() ? ezdox::dump_config(config, "yaml") : ezdox::config_key(config, key));
      return 0;
    }

    if (cmd == "config-run" || cmd == "run") {
      auto config = ezdox::load_config(opt(parsed, "config", ezdox::find_default_config().string()));
      ezdox::RunOptions options;
      options.dry_run = has(parsed, "dry-run");
      options.workdir = opt(parsed, "workdir");
      options.environment = kvs(parsed, "env");
      options.timeout_seconds = parse_timeout(opt(parsed, "timeout"));
      options.passthrough_args = parsed.positionals;
      return ezdox::run_named(config, opt(parsed, "name"), options);
    }

    if (cmd == "bundle-build") {
      ezdox::build_bundle(opt(parsed, "source"), opt(parsed, "output"), opt(parsed, "name"), opt(parsed, "version"), opt(parsed, "description"));
      return 0;
    }
    if (cmd == "bundle-install") {
      ezdox::install_bundle(opt(parsed, "bundle"), opt(parsed, "home"), has(parsed, "force") || has(parsed, "replace"));
      return 0;
    }
    if (cmd == "bundle-list") {
      for (const auto &bundle : ezdox::list_bundles(opt(parsed, "home"))) {
        std::cout << bundle.filename().string();
        if (has(parsed, "long")) std::cout << "\t" << bundle.string();
        std::cout << "\n";
      }
      return 0;
    }
    if (cmd == "bundle-remove") {
      ezdox::remove_bundle(opt(parsed, "name"), opt(parsed, "home"));
      return 0;
    }
    if (cmd == "bundle-inspect") {
      auto entries = ezdox::inspect_bundle(opt(parsed, "bundle"));
      if (has(parsed, "json")) {
        std::cout << "[";
        for (std::size_t index = 0; index < entries.size(); ++index) std::cout << (index ? "," : "") << '"' << entries[index] << '"';
        std::cout << "]\n";
      } else {
        for (const auto &entry : entries) std::cout << entry << "\n";
      }
      return 0;
    }

    if (cmd == "find") {
      auto items = ezdox::scan_sources_filtered(to_paths(vals(parsed, "source")), to_paths(vals(parsed, "exclude")), {}, opt(parsed, "command"), vals(parsed, "glob"));
      if (has(parsed, "count")) {
        std::cout << items.size() << "\n";
      } else if (has(parsed, "summary")) {
        std::cout << "doc_items: " << items.size() << "\n";
      } else if (has(parsed, "json")) {
        std::cout << "[";
        for (std::size_t index = 0; index < items.size(); ++index) {
          const auto &item = items[index];
          std::cout << (index ? "," : "")
                    << "{\"file\":\"" << json_escape(item.file.generic_string())
                    << "\",\"line\":" << item.line
                    << ",\"end_line\":" << item.end_line
                    << ",\"kind\":\"" << json_escape(item.kind)
                    << "\",\"symbol\":\"" << json_escape(item.symbol)
                    << "\",\"brief\":\"" << json_escape(item.brief)
                    << "\",\"params\":{";
          std::size_t param_index = 0;
          for (const auto &[key, value] : item.params) {
            std::cout << (param_index++ ? "," : "") << '"' << json_escape(key) << "\":\"" << json_escape(value) << '"';
          }
          std::cout << "},\"returns\":\"" << json_escape(item.returns) << "\"}";
        }
        std::cout << "]\n";
      } else {
        for (const auto &item : items) {
          std::cout << item.file << ":" << item.line << ": "
                    << (item.symbol.empty() ? "" : item.symbol + ": ")
                    << (item.brief.empty() ? item.text : item.brief) << "\n";
        }
      }
      return 0;
    }

    if (cmd == "generate") {
      ezdox::Config config = fs::exists(opt(parsed, "config", "")) ? ezdox::load_config(opt(parsed, "config")) : ezdox::default_config();
      if (!vals(parsed, "source").empty()) config.sources = to_paths(vals(parsed, "source"));
      if (!vals(parsed, "include").empty()) config.includes = to_paths(vals(parsed, "include"));
      if (!vals(parsed, "exclude").empty()) config.excludes = to_paths(vals(parsed, "exclude"));
      if (!vals(parsed, "targets").empty()) config.targets = vals(parsed, "targets");
      if (!vals(parsed, "markups").empty()) config.markups = vals(parsed, "markups");
      auto out = fs::path(opt(parsed, "output", "build/docs"));
      if (has(parsed, "clean") && fs::exists(out)) fs::remove_all(out);
      auto tpl = opt(parsed, "template");
      if (!tpl.empty()) ezdox::generate(config, out, fs::path(tpl));
      else ezdox::generate(config, out);
      if (has(parsed, "profile")) std::cout << "items=" << ezdox::scan_sources(config.sources, config.excludes, {}).size() << "\n";
      std::cout << out << "\n";
      return 0;
    }

    if (cmd == "install") {
      ezdox::copy_install(opt(parsed, "output"), opt(parsed, "dest"), has(parsed, "update"), opt(parsed, "mode", "copy"));
      return 0;
    }

    if (cmd == "doctor") {
      auto resolved = ezdox::resolve_paths();
      if (has(parsed, "fix")) {
        fs::create_directories(resolved.bundles);
        fs::create_directories(resolved.cache);
        fs::create_directories(resolved.markups);
        fs::create_directories(resolved.targets);
      }
      std::cout << "home=" << resolved.home << "\n"
                << "config=" << ezdox::find_default_config() << "\n"
                << "ok\n";
      return 0;
    }

    print_help();
    return 3;
  } catch (const std::exception &error) {
    std::cerr << "ezdox: " << error.what() << "\n";
    return 1;
  }
}
