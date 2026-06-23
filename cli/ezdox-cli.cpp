#include "EzDox.hpp"
#include "Klyspec.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {
using PR = klyspec::ParseResult;
struct CliOption { std::string id; std::vector<std::string> names; std::string type; bool required=false; };
struct CliCommand { std::string name; std::string description; std::vector<CliOption> options; };
struct CliManifest { std::vector<CliOption> global_options; std::map<std::string, CliCommand> commands; };

std::string trim(std::string s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
  return s;
}
std::string opt(const PR &r, const std::string &k, const std::string &d = {}) {
  auto it = r.values.find(k);
  return it == r.values.end() || it->second.empty() ? d : it->second.back();
}
bool has(const PR &r, const std::string &k) { return r.values.contains(k); }
std::vector<std::string> vals(const PR &r, const std::string &k) {
  auto it = r.values.find(k); return it == r.values.end() ? std::vector<std::string>{} : it->second;
}
std::vector<fs::path> paths(const std::vector<std::string> &xs) { std::vector<fs::path> out; for (auto &x: xs) out.emplace_back(x); return out; }
std::string option_id(const std::vector<std::string> &names) {
  for (auto n : names) if (n.rfind("--",0)==0) return n.substr(2);
  if (!names.empty() && names.front().rfind("-",0)==0) return names.front().substr(1);
  return {};
}
std::vector<std::string> parse_names(const std::string &line) {
  std::vector<std::string> names;
  std::regex q(R"re("([^"]+)"|'([^']+)')re");
  for (std::sregex_iterator i(line.begin(), line.end(), q), e; i!=e; ++i) names.push_back((*i)[1].matched ? (*i)[1].str() : (*i)[2].str());
  return names;
}
int indent_of(const std::string &line) { int n=0; while (n < static_cast<int>(line.size()) && line[n]==' ') ++n; return n; }
CliManifest fallback_manifest() {
  CliManifest m;
  for (auto c : {"help","version","paths","config-scaffold","config-validate","config-print","config-run","bundle-build","bundle-install","bundle-list","bundle-remove","bundle-inspect","find","generate","install","run","doctor"}) m.commands[c] = {c,"",{}};
  return m;
}
void add_option(CliCommand &cmd, CliOption option) {
  if (option.id.empty()) option.id = option_id(option.names);
  if (option.id.empty()) return;
  for (auto &existing : cmd.options) if (existing.id == option.id) return;
  cmd.options.push_back(std::move(option));
}
CliManifest load_cli_manifest(const fs::path &path = "manifests/ezdox-cli.yaml") {
  std::ifstream in(path);
  if (!in) return fallback_manifest();
  std::vector<std::string> lines; std::string line;
  while (std::getline(in,line)) lines.push_back(line);
  CliManifest m;
  std::string current_top, current_sub;
  bool in_commands=false, in_global_options=false, in_subcommands=false, in_options=false;
  int commands_indent=-1, subcommands_indent=-1, options_indent=-1;
  CliOption pending;
  bool have_pending=false;
  auto flush = [&](){
    if (have_pending) {
      auto key = current_sub.empty() ? current_top : current_top + "-" + current_sub;
      if (!key.empty()) { m.commands[key].name = key; add_option(m.commands[key], pending); }
      pending = {}; have_pending=false;
    }
  };
  auto add_global = [&](CliOption option) {
    if (option.id.empty()) option.id = option_id(option.names);
    if (option.id.empty()) return;
    for (auto &existing : m.global_options) if (existing.id == option.id) return;
    m.global_options.push_back(std::move(option));
  };
  auto flush_global = [&](){
    if (have_pending) { add_global(pending); pending = {}; have_pending=false; }
  };
  for (auto &raw : lines) {
    auto t = trim(raw); if (t.empty() || t[0]=='#') continue;
    int ind = indent_of(raw);
    if (ind == 0 && t == "global_options:") { flush_global(); in_global_options=true; in_commands=false; options_indent=0; continue; }
    if (ind == 0 && t == "commands:") { flush_global(); flush(); in_global_options=false; in_commands=true; commands_indent=0; continue; }
    if (in_global_options) {
      if (ind == 2 && t.rfind("- names:",0)==0) { flush_global(); pending.names=parse_names(t); have_pending=true; continue; }
      if (!have_pending) continue;
      if (t.rfind("type:",0)==0) pending.type=trim(t.substr(5));
      else if (t.rfind("required:",0)==0) pending.required=(trim(t.substr(9))=="true");
      continue;
    }
    if (!in_commands) continue;
    if (ind <= commands_indent && t.back()==':' && t != "commands:") break;
    std::smatch mkey;
    if (ind == 2 && std::regex_match(t, mkey, std::regex(R"(([A-Za-z_][A-Za-z0-9_-]*):)"))) {
      flush(); current_top=mkey[1].str(); current_sub.clear(); in_subcommands=false; in_options=false; m.commands[current_top].name=current_top; continue;
    }
    if (ind == 4 && t == "subcommands:") { flush(); in_subcommands=true; subcommands_indent=4; continue; }
    if (in_subcommands && ind == 6 && std::regex_match(t, mkey, std::regex(R"(([A-Za-z_][A-Za-z0-9_-]*):)"))) {
      flush(); current_sub=mkey[1].str(); in_options=false; auto key=current_top+"-"+current_sub; m.commands[key].name=key; continue;
    }
    if ((ind == 4 || ind == 8) && t == "options:") { flush(); in_options=true; options_indent=ind; continue; }
    if (in_options && ind <= options_indent && t.back()==':') { flush(); in_options=false; }
    if (!in_options) continue;
    if (t.rfind("- names:",0)==0) { flush(); pending.names=parse_names(t); have_pending=true; continue; }
    if (!have_pending) continue;
    if (t.rfind("type:",0)==0) pending.type=trim(t.substr(5));
    else if (t.rfind("required:",0)==0) pending.required=(trim(t.substr(9))=="true");
  }
  flush();
  auto fb = fallback_manifest();
  for (auto &[name, cmd] : fb.commands) if (!m.commands.contains(name)) m.commands[name]=cmd;
  return m;
}
klyspec::Registry registry_from_manifest(const CliManifest &manifest) {
  klyspec::Registry r;
  for (auto &[name, cmd] : manifest.commands) {
    r.register_command({name, cmd.description, {}, {}});
    for (auto &o : manifest.global_options) {
      klyspec::ArgumentSpec a; a.id=o.id; a.names=o.names; a.required=false;
      if (o.type == "bool" || o.type == "count") { a.kind=klyspec::ArgumentKind::flag; a.value_policy=klyspec::ValuePolicy::none; }
      else { a.kind=klyspec::ArgumentKind::repeatable; a.value_policy=klyspec::ValuePolicy::required; }
      r.register_argument(name, a);
    }
    for (auto &o : cmd.options) {
      klyspec::ArgumentSpec a; a.id=o.id; a.names=o.names; a.required=o.required;
      if (o.type == "bool") { a.kind=klyspec::ArgumentKind::flag; a.value_policy=klyspec::ValuePolicy::none; }
      else { a.kind=klyspec::ArgumentKind::repeatable; a.value_policy=klyspec::ValuePolicy::required; }
      r.register_argument(name, a);
    }
  }
  return r;
}
void help(const CliManifest &manifest, const std::string &command = {}) {
  if (command.empty()) {
    std::cout << "ezdox-cli <command> [options]\ncommands:";
    std::set<std::string> tops;
    for (auto &[name, _] : manifest.commands) tops.insert(name.substr(0, name.find('-')));
    for (auto &c : tops) std::cout << ' ' << c;
    std::cout << "\n";
    return;
  }
  std::cout << "ezdox-cli " << command << " [options]\n";
  for (auto &[name, cmd] : manifest.commands) if (name == command || name.rfind(command+"-",0)==0) {
    std::cout << "  " << name << "\n";
    for (auto &o : cmd.options) { std::cout << "    "; for (auto &n : o.names) std::cout << n << ' '; std::cout << "\n"; }
  }
}
std::map<std::string,std::string> kvs(const PR &r, const std::string &id) {
  std::map<std::string,std::string> out;
  for (auto &x : vals(r,id)) if (auto p=x.find('='); p!=std::string::npos) out[x.substr(0,p)] = x.substr(p+1);
  return out;
}
std::optional<unsigned> parse_timeout(const std::string &s) {
  if (s.empty()) return std::nullopt;
  unsigned n=0; for (char c : s) if (std::isdigit(static_cast<unsigned char>(c))) n = n*10 + static_cast<unsigned>(c-'0');
  if (n == 0) return std::nullopt;
  if (s.ends_with("ms")) return std::max(1u, n/1000u);
  if (s.ends_with("m")) return n*60u;
  return n;
}
std::string json_escape(std::string_view s) {
  std::string out;
  for (char c : s) {
    if (c == '\\') out += "\\\\";
    else if (c == '"') out += "\\\"";
    else if (c == '\n') out += "\\n";
    else out.push_back(c);
  }
  return out;
}
}

int main(int argc, char **argv) {
  try {
    auto manifest = load_cli_manifest();
    if (argc < 2) { help(manifest); return 0; }
    std::string cmd = argv[1];
    int start = 2;
    if ((cmd=="config" || cmd=="bundle") && argc >= 3) { cmd += "-" + std::string(argv[2]); start = 3; }
    if (cmd == "--version") cmd = "version";
    if (cmd == "-h" || cmd == "--help") cmd = "help";
    std::vector<std::string> args;
    for (int i=start;i<argc;++i) args.emplace_back(argv[i]);
    auto reg = registry_from_manifest(manifest);
    klyspec::KlyCLIService cli(reg);
    auto parsed = cli.parse(cmd, args);
    if (!parsed.ok) { for (auto &d: parsed.diagnostics) std::cerr << d << "\n"; return 3; }
    if (has(parsed,"help")) { help(manifest, cmd); return 0; }
    if (has(parsed,"version")) { std::cout << ezdox::version() << "\n"; return 0; }

    if (cmd=="help") { help(manifest, parsed.positionals.empty()?std::string{}:parsed.positionals.front()); return 0; }
    if (cmd=="version") { std::cout << ezdox::version() << "\n"; if (has(parsed,"long")) std::cout << "home: " << ezdox::resolve_paths().home << "\n"; return 0; }
    if (cmd=="paths") {
      auto p=ezdox::resolve_paths(opt(parsed,"home")); std::map<std::string,fs::path> ps{{"home",p.home},{"bundles",p.bundles},{"markups",p.markups},{"targets",p.targets},{"cache",p.cache},{"config",p.config}};
      bool any=false; for (auto &[k,v]: ps) if (has(parsed,k)) { std::cout<<k<<": "<<v<<"\n"; any=true; }
      if (!any || has(parsed,"all")) for (auto &[k,v]: ps) std::cout<<k<<": "<<v<<"\n"; return 0;
    }
    if (cmd=="config-scaffold") {
      ezdox::Config c; c.project=opt(parsed,"project",c.project); c.version=opt(parsed,"project-version",c.version);
      if (!vals(parsed,"source").empty()) c.sources=paths(vals(parsed,"source")); c.includes=paths(vals(parsed,"include")); c.excludes=paths(vals(parsed,"exclude"));
      if (!vals(parsed,"targets").empty()) c.targets=vals(parsed,"targets"); if (!vals(parsed,"markups").empty()) c.markups=vals(parsed,"markups");
      if (has(parsed,"with-commands")) c.commands["build"]="ezdox-cli generate -C EZDox.yaml -O build/docs";
      if (has(parsed,"with-pipelines")) c.pipelines["publish"]={"build","echo publish"};
      auto out=fs::path(opt(parsed,"out")); if (out.empty()) throw std::runtime_error("--out required");
      if (fs::exists(out) && !(has(parsed,"overwrite") || has(parsed,"yes"))) throw std::runtime_error("output exists; use --overwrite");
      ezdox::write_config(c,out,opt(parsed,"format","yaml")); std::cout << out << "\n"; return 0;
    }
    if (cmd=="config-validate") { auto c=ezdox::load_config(opt(parsed,"config",ezdox::find_default_config().string())); auto e=ezdox::validate_config(c); if (has(parsed,"json")) std::cout << "{\"errors\":" << e.size() << "}\n"; else for(auto &x:e) std::cout<<x<<"\n"; return e.empty()?0:2; }
    if (cmd=="config-print") { auto c=ezdox::load_config(opt(parsed,"config",ezdox::find_default_config().string())); auto key=opt(parsed,"key"); std::cout << (key.empty()?ezdox::dump_config(c,"yaml"):ezdox::config_key(c,key)); return 0; }
    if (cmd=="config-run" || cmd=="run") { auto c=ezdox::load_config(opt(parsed,"config",ezdox::find_default_config().string())); ezdox::RunOptions ro; ro.dry_run=has(parsed,"dry-run"); ro.workdir=opt(parsed,"workdir"); ro.environment=kvs(parsed,"env"); ro.timeout_seconds=parse_timeout(opt(parsed,"timeout")); ro.passthrough_args=parsed.positionals; return ezdox::run_named(c,opt(parsed,"name"),ro); }
    if (cmd=="bundle-build") { ezdox::build_bundle(opt(parsed,"source"),opt(parsed,"output"),opt(parsed,"name"),opt(parsed,"version"),opt(parsed,"description")); return 0; }
    if (cmd=="bundle-install") { ezdox::install_bundle(opt(parsed,"bundle"),opt(parsed,"home"),has(parsed,"force")||has(parsed,"replace")); return 0; }
    if (cmd=="bundle-list") { for(auto &b: ezdox::list_bundles(opt(parsed,"home"))) std::cout<<b.filename().string()<<(has(parsed,"long")?"\t"+b.string():"")<<"\n"; return 0; }
    if (cmd=="bundle-remove") { ezdox::remove_bundle(opt(parsed,"name"),opt(parsed,"home")); return 0; }
    if (cmd=="bundle-inspect") { auto entries=ezdox::inspect_bundle(opt(parsed,"bundle")); if (has(parsed,"json")) { std::cout<<"["; for(size_t i=0;i<entries.size();++i) std::cout<<(i?",":"")<<'"'<<entries[i]<<'"'; std::cout<<"]\n"; } else for(auto &e: entries) std::cout<<e<<"\n"; return 0; }
    if (cmd=="find") { auto items=ezdox::scan_sources_filtered(paths(vals(parsed,"source")),paths(vals(parsed,"exclude")),{},opt(parsed,"command"),vals(parsed,"glob")); if (has(parsed,"count")) std::cout<<items.size()<<"\n"; else if (has(parsed,"summary")) std::cout<<"doc_items: "<<items.size()<<"\n"; else if (has(parsed,"json")) { std::cout<<"["; for(size_t i=0;i<items.size();++i) { auto &it=items[i]; std::cout<<(i?",":"")<<"{\"file\":\""<<json_escape(it.file.generic_string())<<"\",\"line\":"<<it.line<<",\"end_line\":"<<it.end_line<<",\"kind\":\""<<json_escape(it.kind)<<"\",\"symbol\":\""<<json_escape(it.symbol)<<"\",\"brief\":\""<<json_escape(it.brief)<<"\",\"params\":{"; size_t n=0; for(auto &[k,v]:it.params) std::cout<<(n++?",":"")<<"\""<<json_escape(k)<<"\":\""<<json_escape(v)<<"\""; std::cout<<"},\"returns\":\""<<json_escape(it.returns)<<"\"}"; } std::cout<<"]\n"; } else for(auto &i:items) std::cout<<i.file<<":"<<i.line<<": "<<(i.symbol.empty()?"":i.symbol+": ")<<(i.brief.empty()?i.text:i.brief)<<"\n"; return 0; }
    if (cmd=="generate") { ezdox::Config c = fs::exists(opt(parsed,"config","")) ? ezdox::load_config(opt(parsed,"config")) : ezdox::default_config(); if (!vals(parsed,"source").empty()) c.sources=paths(vals(parsed,"source")); if (!vals(parsed,"include").empty()) c.includes=paths(vals(parsed,"include")); if (!vals(parsed,"exclude").empty()) c.excludes=paths(vals(parsed,"exclude")); if (!vals(parsed,"targets").empty()) c.targets=vals(parsed,"targets"); if (!vals(parsed,"markups").empty()) c.markups=vals(parsed,"markups"); auto out=fs::path(opt(parsed,"output","build/docs")); if (has(parsed,"clean") && fs::exists(out)) fs::remove_all(out); ezdox::generate(c,out); if (has(parsed,"profile")) std::cout<<"items="<<ezdox::scan_sources(c.sources,c.excludes,{}).size()<<"\n"; std::cout<<out<<"\n"; return 0; }
    if (cmd=="install") { ezdox::copy_install(opt(parsed,"output"),opt(parsed,"dest"),has(parsed,"update"),opt(parsed,"mode","copy")); return 0; }
    if (cmd=="doctor") { auto p=ezdox::resolve_paths(); if (has(parsed,"fix")) { fs::create_directories(p.bundles); fs::create_directories(p.cache); fs::create_directories(p.markups); fs::create_directories(p.targets); } std::cout << "home="<<p.home<<"\nconfig="<<ezdox::find_default_config()<<"\ncommands="<<manifest.commands.size()<<"\nok\n"; return 0; }
    help(manifest); return 3;
  } catch (const std::exception &e) { std::cerr << "ezdox: " << e.what() << "\n"; return 1; }
}
