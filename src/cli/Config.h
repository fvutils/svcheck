/*
 * Config.h
 *
 * Copyright 2026 Matthew Ballance and Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License"); you may
 * not use this file except in compliance with the License.
 * You may obtain a copy of the License at:
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 *
 * `svcheck --config FILE` (svcheck-plan P2.3, P2.9). The file is YAML or
 * JSON, as below, or TOML (`.toml`): the same keys at the file's top level,
 * or under `[tool.svcheck]` in a pyproject.toml.
 *
 *   svcheck:
 *     rules: [path...]                 rule files or directories, as --rules
 *     profile: recommended
 *     select: [selector...]
 *     ignore: [selector...]
 *     rules-version: "2026.1"
 *     rule: {<ID or name>: {<option>: value}}
 *     severity: {<selector>: error | warning | info | off}
 *     warnings: {error: true | [selector...], no-error: [...], none: bool}
 *     overrides:                       in order; a later one wins
 *       - files: [glob...]             relative to the file's directory
 *         context: agent               or [labels], "agent(apb)" for one unit
 *         profile, select, ignore, rule
 *     preset: lowrisc-dv               a built-in preset (--preset wins)
 *     library: [glob...]               library code (S-6), as --library-dir
 *     contexts:                        declared contexts (sv-contexts.md §3.1)
 *       - files: [glob...]             the carriers declared in these files
 *         packages: [glob...]          or these packages (by name)
 *         context: vip                 "label" or "label(unit)"
 *         axis: provenance             the label's axis
 *
 * Paths and globs are relative to the file's directory.
 *
 * A preset (svcheck-plan P2.6, Q-UVM3) is a built-in file,
 * rules/presets/<name>.yaml, in the same format with fewer keys:
 *
 *   svcheck:
 *     summary: one line, for the error that lists them
 *     select: [selector...]            the pack, or some of it
 *     ignore: [selector...]
 *     rule: {<ID or name>: {<option>: value}}
 *     rules: [file...]                 built-in rule files beside it (its classifiers)
 *
 * Its select, ignore and rule are a layer under the configuration's.
 */
#pragma once
#include <string>
#include <vector>
#include "yaml/YamlDoc.h"

namespace svcheck {
namespace lint {
class JsonWriter;
}
namespace cli {

/** A context the configuration declares for some carriers (P2.4). */
struct DeclaredContextRule {
    std::vector<std::string>    files;
    std::vector<std::string>    packages;
    std::string                 label;
    std::string                 unit;
    std::string                 axis;
};

/** A built-in preset (rules/presets/<name>.yaml). */
struct Preset {
    std::string                         name;
    std::string                         file;       // "svcheck:rules/presets/<name>.yaml"
    std::string                         summary;
    lint::yaml::NodeUP                  doc;
    const lint::yaml::Node              *root = nullptr;    // the `svcheck:` mapping
    std::vector<std::string>            rules;      // built-in file names
};

struct Config {
    std::string                         path;       // "" for none
    std::string                         dir;        // its directory, absolute
    lint::yaml::NodeUP                  doc;
    const lint::yaml::Node              *root = nullptr;    // the `svcheck:` mapping
    std::vector<std::string>            rules;      // absolute
    std::vector<DeclaredContextRule>    contexts;
    std::vector<std::string>            library;    // `library:` globs, relative to dir
    std::string                         preset;     // `preset:`, "" for none
    Preset                              presetDef;  // the preset run (--preset or `preset:`)
};


/** The built-in presets' names, sorted. */
std::vector<std::string> presetNames();

/** Reads preset `name`; false with `err` when there is none or it is not valid. */
bool readPreset(const std::string &name, Preset &out, std::string &err);

/**
 * The configuration svcheck reads without --config: the first svcheck.toml,
 * or pyproject.toml with a [tool.svcheck] table (svcheck.toml wins in one
 * directory), in `start` or a directory above it, up to the first that
 * holds `.git`. "" when there is none.
 */
std::string discoverConfig(const std::string &start);

/** Reads `path` into `out`; false with `err` (one line per problem) when it is not valid. */
bool readConfig(const std::string &path, Config &out, std::string &err);

/** A YAML node as JSON. */
void writeJson(lint::JsonWriter &w, const lint::yaml::Node *n);

}
}
