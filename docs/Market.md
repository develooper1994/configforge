# The market for configuration tools

Most people who change configuration do not write the program that
reads it. They are operations staff, site reliability engineers, IT
staff, release engineers and embedded integrators. They edit a file, a
key in a store or a build option, and they need to know what that change
does before it reaches a machine. ConfigForge means to be a lens over the
stores they already use (git, files, Consul, etcd), not a store itself.
The plan for this is in [Roadmap.md](Roadmap.md), section "For the people
who change configuration".

This page records what exists today and where a field looks open. It is
research from 2026-11-19, kept so that the decisions on the roadmap rest
on something. On 2026-12-12 (G-10) every row was read against the tool's
own repository or the vendor's own page. A mark "(unconfirmed: ...)" that
remains says why it could not be read.

## How large the problem is

- **Yin et al., SOSP 2011.** 546 real misconfigurations were studied:
  309 from a commercial storage system deployed at thousands of
  customers, and 237 from four open source systems. 70.0% to 85.5% were
  mistakes in setting parameters. Of the cases in the storage vendor's
  (COMP-A's) customer-support database, 27% were configuration related
  (section 3, Figure 1(a)); the figure is about that one vendor's cases,
  not customer cases in general.
  [Paper (SOSP 2011 proceedings)](https://sigops.org/s/conferences/sosp/2011/current/2011-Cascais/printable/12-yin.pdf),
  [Illinois repository](https://www.ideals.illinois.edu/items/31156)
  (its description says "38.1%~53.7% of parameter mistakes are caused by
  illegal parameters"). The NetApp page that used to carry the paper
  leads to NetApp's home page on 2026-12-12.
- **Google SRE Workbook, appendix C.** In postmortems from 2010 to 2017,
  a configuration push triggered 31% of outages and a binary push 37%.
  [Table C-1](https://sre.google/workbook/postmortem-analysis/). The
  often quoted figure is the SRE book's: "SRE has found that roughly 70%
  of outages are due to changes in a live system"
  ([Introduction](https://sre.google/sre-book/introduction/)).
- **CrowdStrike, 19 July 2024.** A content update (Channel File 291) got
  through a content validator with a logic error, and Microsoft
  estimated 8.5 million Windows devices were affected.
  [Root cause analysis](https://www.crowdstrike.com/wp-content/uploads/2024/08/Channel-File-291-Incident-Root-Cause-Analysis-08.06.2024.pdf),
  [TechTarget](https://techtarget.com/searchsecurity/news/366602392/CrowdStrike-details-errors-that-led-to-mass-IT-outage).
- **Cloudflare, 18 November 2025.** A generated Bot Management feature
  file doubled in size and passed the proxy's limit of 200 features. The
  result was HTTP 5xx errors from about 11:20 to 17:06 UTC, nearly six
  hours. Cloudflare now hardens its own configuration files "in the same
  way" as user input.
  [Cloudflare post](https://blog.cloudflare.com/18-november-2025-outage/).
- **Meta, 4 October 2021.** An outage of about six hours. Meta's own post
  says it "was triggered by the system that manages our global backbone
  network capacity": a command run in routine maintenance took down the
  backbone's connections, and "a bug in that audit tool prevented it from
  properly stopping the command".
  [More details about the October 4 outage](https://engineering.fb.com/2021/10/05/networking-traffic/outage-details/),
  [report in The Star](https://www.thestar.com.my/tech/tech-news/2021/10/05/facebook-says-root-cause-of-outage-was-faulty-configuration-change).
- **Xu et al., FSE 2015.** Systems carry far more parameters than users
  need: for parameters with many options, real users typically use two or
  three. The paper counts the parameters ("knobs") of four systems
  (Table 2): Storage-A 412, Apache 587, MySQL 461, Hadoop 312. Its study
  of how users set them (Table 3) covers fewer: Storage-A 412, Apache 90,
  MySQL 221 (only the parameters common to the versions studied), and
  leaves Hadoop out because its dataset "is not large enough to be
  statistically significant".
  [Paper (ESEC/FSE 2015 proceedings)](https://cs.unibg.it/esecfse_proceedings/fse15/p307-xu.pdf),
  [summary](https://neverworkintheory.org/2016/06/09/too-many-knobs.html),
  which quotes the paper: "Only a small percentage (6.1%-16.7%) of
  configuration parameters are set by the majority of users".
- **Liu, Zhou, Zhang et al., arXiv 2024, "Rethinking Software
  Misconfigurations in the Real World: An Empirical Study and Literature
  Analysis".** [Paper](https://arxiv.org/pdf/2412.11121). It studies "772
  real-world misconfiguration issues" from seven systems; "insufficient
  feedback messages affect 14.51% (112/772) of real-world cases"; and "only
  eleven tools and four datasets are publicly available".

## Who serves what

Columns: "fields" lists which of the five fields below the tool covers;
"p" means in part, "-" means none. "Active" is "yes" when the latest push
is within 365 days of the day of reading, with that day; a vendor's
service is "yes" when the vendor's page offers and prices it.

### Configuration languages

They are languages for writing configuration. The user adopts one as the
source of truth; none reads an existing estate of YAML, INI or TOML as a
lens.

Read on 2026-12-12: licence from the repository's licence file (GitHub's detection of it, and the file itself where GitHub names none or differs), activity from the latest push. Latest releases could not be read from where this was done, so activity is the push.

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [CUE](https://github.com/cue-lang/cue) | language, validator | Apache-2.0 | yes, push of 2026-12-11 | 3 p |
| [KCL](https://github.com/kcl-lang/kcl) | language | Apache-2.0 | yes, push of 2026-12-08 | - |
| [Pkl](https://github.com/apple/pkl) | language | Apache-2.0 | yes, push of 2026-12-11 | - |
| [Jsonnet](https://github.com/google/jsonnet) | templating | Apache-2.0 | yes, push of 2026-03-30 ([go-jsonnet](https://github.com/google/go-jsonnet): 2026-07-10) | - |
| [Dhall](https://github.com/dhall-lang/dhall-haskell) | language | BSD-3-Clause | yes, push of 2026-12-12 (the standard, [dhall-lang](https://github.com/dhall-lang/dhall-lang): 2026-10-06) | - |
| [Nickel](https://github.com/nickel-lang/nickel) | language | MIT | yes, push of 2026-12-11 | - |

### Policy and validation

Read on 2026-12-12: licence from the repository's licence file (GitHub's detection of it, and the file itself where GitHub names none or differs), activity from the latest push. Latest releases could not be read from where this was done, so activity is the push.

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [OPA](https://github.com/open-policy-agent/opa), [conftest](https://github.com/open-policy-agent/conftest) | policy engine, CLI | Apache-2.0 (conftest's from its LICENSE file) | yes, pushes of 2026-12-12 and 2026-12-10 | 3 p |
| [Kyverno](https://github.com/kyverno/kyverno) | Kubernetes policy | Apache-2.0 | yes, push of 2026-12-11 | 3 p |
| [Checkov](https://github.com/bridgecrewio/checkov) | IaC scanner | Apache-2.0 | yes, push of 2026-12-02 | 3 p |
| [kubeconform](https://github.com/yannh/kubeconform) | Kubernetes schema check | Apache-2.0 | yes, push of 2026-06-13 | 3 p |
| [yamllint](https://github.com/adrienverge/yamllint) | YAML style and syntax | GPL-3.0 | yes, push of 2026-09-19 | - |
| [JSON Schema Store](https://github.com/SchemaStore/schemastore) | catalogue of schemas | Apache-2.0 | yes, push of 2026-12-11 | - |
| [Datree](https://github.com/datreeio/datree) | Kubernetes policy | Apache-2.0; its README: "Since July 2023, the commercial company that supports and actively maintains this project has been closed." | archived (last push 2024-04-23) | - |

### Semantic diff

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [dyff](https://github.com/homeport/dyff) | YAML and JSON diff | MIT | yes, v1.12.0 seen | 1 p, 2 p (as git external diff) |
| [diffx](https://lib.rs/crates/diffx) | JSON, YAML, TOML, XML, INI, CSV diff | MIT | yes, v0.7.1 of 2026-03-18 | 1 p (no units, schema or secrets mentioned) |
| [confdiff](https://github.com/esperanza-volkov/confdiff) | JSON, JSONC, YAML, TOML, INI, .env, .properties, CSV, XML diff, across formats | MIT (its LICENSE file) | yes, v0.17.4 (npm), push of 2026-09-22 | 1 p, 3 p (secrets redacted, as claimed by its own listing) |
| [configdiff](https://github.com/daniissac/configdiff) | JSON, YAML, TOML, INI tree compare | MIT (its LICENSE file) | yes, v0.1.1 on PyPI of 2026-09-10 | 1 p |
| [graphtage](https://github.com/trailofbits/graphtage), [difftastic](https://github.com/Wilfred/difftastic), [jd](https://github.com/josephburnett/jd), [json-diff](https://github.com/andreyvit/json-diff), [yq](https://github.com/mikefarah/yq)-based diffs | structure diff | LGPL-3.0 (graphtage); MIT (the others) | yes, pushes of 2026-11-24, 2026-12-03, 2026-11-29, 2026-11-08 and 2026-12-10 | 1 p, 2 p |

The README of dyff shows use through `git log --ext-diff` and
`KUBECTL_EXTERNAL_DIFF`
([README](https://raw.githubusercontent.com/homeport/dyff/main/README.md)).
No tool seen in the search compares "30s" with "30000ms".

confdiff, read on 2026-12-12 in [its README](https://raw.githubusercontent.com/esperanza-volkov/confdiff/main/README.md)
and its LICENSE file (MIT). Formats: JSON with comments, YAML, TOML,
INI, `.env`, Java `.properties`, CSV/TSV and XML ("Eight formats, one
tool"), compared across formats. For the five questions:

- **Units compared as values:** no. Its README has no word on units or
  durations; `--loose` only treats `"3"`/`3` and `"true"`/`true` as equal.
- **Ranges or a contract:** no. It has no schema option; `--ignore`,
  `--only`, `--array-key` and `--csv-key` shape what is compared.
- **Secrets compared by digest:** yes. "`--redact` masks secret values as
  a stable fingerprint", chosen by key-name heuristics,
  `--redact-key <glob>` and `--redact-entropy`.
- **Provenance of a value:** no. It compares two inputs; nothing names a
  layer a value came from.
- **Pull request output beyond redaction:** yes. A GitHub Action
  (`esperanza-volkov/confdiff@v1`) "posts a single sticky comment showing
  only the key/value changes", with inputs `paths`, `args`, `redact`,
  `base`, `comment` and `fail-on-diff`; `--json` gives machine-readable
  output. It also ships an MCP server.

diffx, at its tag v0.7.1 of 2026-03-18 (a shallow clone of
[its repository](https://github.com/kako-jun/diffx)): no Rust source uses the word
"unit" or "secret", and "schema" appears once, in a test's comment. Its
README's options are `--ignore-keys-regex`, `--array-id-key`,
`--epsilon`, `--ignore-case` and `--ignore-whitespace`.

### Stores and services

They store values and keep a history; none reads a contract across
formats.

Read on 2026-12-12: licence from the repository's licence file (GitHub's detection of it, and the file itself where GitHub names none or differs), activity from the latest push. Latest releases could not be read from where this was done, so activity is the push.

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [Consul KV](https://github.com/hashicorp/consul) | store | BUSL-1.1 (its LICENSE file: "Consul Version 1.17.0 or later") | yes, push of 2026-12-12 | - |
| [etcd](https://github.com/etcd-io/etcd) | store | Apache-2.0 | yes, push of 2026-12-12 | - |
| AWS AppConfig | service | commercial: per configuration request and per configuration received ([pricing](https://aws.amazon.com/systems-manager/pricing/)) | yes | 3 p (schema and function validators, staged rollout) |
| Azure App Configuration | service | commercial: Free, Developer, Standard and Premium tiers ([pricing](https://azure.microsoft.com/en-us/pricing/details/app-configuration/)) | yes | - |
| Google Runtime Config | service | commercial; "Beta" on [its page](https://docs.cloud.google.com/deployment-manager/runtime-configurator) | no: part of Deployment Manager, which "reached end of support on March 31, 2026" and is turned down after June 30, 2027 ([deprecations](https://docs.cloud.google.com/deployment-manager/docs/deprecations)) | - |
| [Spring Cloud Config](https://github.com/spring-cloud/spring-cloud-config) | server, git-backed | Apache-2.0 | yes, push of 2026-12-07 | - |
| [Apollo (Ctrip)](https://github.com/apolloconfig/apollo) | server | Apache-2.0 | yes, push of 2026-12-12 | - |
| [Nacos](https://github.com/alibaba/nacos) | server | Apache-2.0 | yes, push of 2026-12-11 | - |

### Feature flags (neighbours only)

They target users or percentages, not files. Fields: none.

| Tool | Kind | License | Active |
| ---- | ---- | ------- | ------ |
| LaunchDarkly | service | commercial: a free Developer plan, Foundation paid by use, Enterprise by contract ([pricing](https://launchdarkly.com/pricing/)) | yes |
| [Unleash](https://github.com/Unleash/unleash) | server | AGPL-3.0 (its LICENSE file) | yes, push of 2026-12-11 |
| [Flagsmith](https://github.com/Flagsmith/flagsmith) | server | BSD-3-Clause | yes, push of 2026-12-12 |

### GitOps and drift

Read on 2026-12-12: licence from the repository's licence file (GitHub's detection of it, and the file itself where GitHub names none or differs), activity from the latest push. Latest releases could not be read from where this was done, so activity is the push.

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [Argo CD](https://github.com/argoproj/argo-cd) | Kubernetes, live against git | Apache-2.0 | yes, push of 2026-12-11 | 4 p |
| [Flux](https://github.com/fluxcd/flux2) | Kubernetes, live against git | Apache-2.0 | yes, push of 2026-12-10 | 4 p |
| [Terraform plan](https://github.com/hashicorp/terraform) | resource drift | BUSL-1.1 (its LICENSE file) | yes, push of 2026-12-11 | 4 p |
| [driftctl](https://github.com/snyk/driftctl) | resource drift | Apache-2.0 | yes, push of 2026-12-11; its README: "This project is now in maintenance mode." | - |
| AWS Config | service | commercial: per configuration item recorded and per rule evaluation ([pricing](https://aws.amazon.com/config/pricing/)) | yes | 4 p |
| [Ansible](https://github.com/ansible/ansible), [Puppet](https://github.com/puppetlabs/puppet), [Chef](https://github.com/chef/chef), [Salt](https://github.com/saltstack/salt) | configuration management | GPL-3.0 (Ansible); Apache-2.0 (the others) | yes, pushes of 2026-12-11, 2026-08-06, 2026-12-11 and 2026-12-11 | 4 p (desired against actual) |

### Secrets in configuration

They find secrets. None masks them in a diff or compares them by digest,
except confdiff's `--redact`, above.

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [gitleaks](https://github.com/gitleaks/gitleaks) | scanner | MIT | yes, push of 2026-12-09 | 3 p |
| [trufflehog](https://github.com/trufflesecurity/trufflehog) | scanner | AGPL-3.0 | yes, push of 2026-12-11 | 3 p |
| [detect-secrets](https://github.com/Yelp/detect-secrets) | scanner | Apache-2.0 | yes, push of 2026-04-02 | 3 p |

### "Why is this value what it is"

Each answers for one system and one format.

Read on 2026-12-12: licence from the repository's licence file (GitHub's detection of it, and the file itself where GitHub names none or differs), activity from the latest push. Latest releases could not be read from where this was done, so activity is the push.

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [`git config --show-origin`](https://github.com/git/git) | git option | GPL-2.0 only (its COPYING file) | yes, push of 2026-12-12 | 1 p (provenance) |
| [Spring Boot actuator `/env`, `/configprops`](https://github.com/spring-projects/spring-boot) | endpoint | Apache-2.0 | yes, push of 2026-12-12 | 1 p (provenance) |
| [.NET `GetDebugView`](https://github.com/dotnet/runtime) | debug text | MIT | yes, push of 2026-12-12 | 1 p (provenance) |
| [`systemd-analyze cat-config`](https://github.com/systemd/systemd) | command | LGPL-2.1-or-later (its README: "for all code, exceptions noted in LICENSES/README.md"; GitHub names GPL-2.0) | yes, push of 2026-12-12 | 1 p (provenance) |

### Embedded configuration

Each works inside its own ecosystem.

Read on 2026-12-12: licence from the repository's licence file (GitHub's detection of it, and the file itself where GitHub names none or differs), activity from the latest push. Latest releases could not be read from where this was done, so activity is the push.

| Tool | Kind | License | Active | Fields |
| ---- | ---- | ------- | ------ | ------ |
| [Zephyr Kconfig and devicetree](https://github.com/zephyrproject-rtos/zephyr) | build-time options | Apache-2.0 | yes, push of 2026-12-12 | 5 p |
| [Linux Kconfig](https://github.com/torvalds/linux) | build-time options | GPL-2.0 (the SPDX lines of `scripts/kconfig/`) | yes, push of 2026-12-11 | 5 p |
| [Yocto](https://github.com/openembedded/openembedded-core) | build system | MIT and GPL-2.0-only ([OpenEmbedded-Core's LICENSE](https://raw.githubusercontent.com/openembedded/openembedded-core/master/LICENSE)) | yes, push of OpenEmbedded-Core's mirror of 2026-12-11; poky's master "is no longer being updated" (its README) | 5 p |
| [ESP-IDF menuconfig, sdkconfig](https://github.com/espressif/esp-idf) | build-time options | Apache-2.0 | yes, push of 2026-12-09 | 5 p |
| AUTOSAR configuration tools | ARXML tools | commercial (unconfirmed: a class of vendors' products, not one tool with one page) | yes (unconfirmed: as for the licence) | 5 p |

## Five fields, and how open each is

1. **A diff of two files of any formats, by value, that knows a
   contract (units, ranges, secrets by digest) and gives provenance.**
   Served by: dyff, diffx, configdiff, jd and similar for structure
   across one to a few formats; confdiff for secret fingerprints
   (`--redact`, read in its README on 2026-12-12). Missing: unit equivalence, range checks, any contract,
   and provenance across layers (file, environment, default). Rating:
   partly served for structure; open for contract and provenance.
2. **git textconv or difftool drivers that show changes by value.**
   Served by: dyff as an external diff, and per-user scripts with `jq`
   or `yq`. Missing: one maintained driver for many formats that
   normalises and masks secrets, so that `git log -p` and `git blame`
   read by value. The search found no dedicated project (unconfirmed:
   G-10 read the listed tools and made no new search).
   Rating: partly served, thin.
3. **Review of configuration-only pull requests: keys changed, values out
   of range, secrets touched, no program run.** Served by: conftest/OPA,
   Checkov, kubeconform, Kyverno, yamllint (pass or fail on rules), and
   confdiff, whose GitHub Action posts one pull request comment with the
   key/value changes of every changed JSON, YAML, TOML, INI, `.env`, CSV
   or XML file, secrets masked on request (read on 2026-12-12). Missing:
   values out of range and keys checked against a schema of keys, not a
   policy language, for those formats and `.properties`. Rating: crowded
   for Kubernetes; for other formats the per-key change report is served
   by confdiff, and the contract (ranges, keys, units) is open.
4. **Drift of one configuration across many hosts, grouped by value.**
   Served by: Ansible, Puppet, Chef and Salt reports; Argo CD and Flux
   for Kubernetes; AWS Config. Missing: a read-only comparison of the
   same files over many hosts, grouped by distinct value ("12 hosts have
   30 s, 3 have 45 s"), with no collector tied to a management tool. No
   dedicated tool was found (unconfirmed: G-10 read the listed tools and
   made no new search). Rating: partly served inside
   management tools; the read-only view looks open.
5. **Embedded configuration validated at build time, with provenance, and
   no parser in the shipped binary.** Served by: Kconfig, devicetree,
   Yocto, sdkconfig and AUTOSAR tools, each inside its own ecosystem.
   Missing: runtime configuration files (JSON, INI, TLV) checked against
   a contract at build time and compiled to constants or an image, with
   provenance, for C89 and MISRA-style code. Rating: partly served per
   ecosystem; open across formats.

## Where the project stands

These are decisions to weigh, not settled ones.

- **Fields 1 and 3 together.** A diff by value that knows the contract
  and gives provenance, delivered as a pull request comment, for the
  formats nobody covers (INI, `.properties`, TOML, XML, mixed estates).
  This is where the gap looks widest.
- **Field 5.** Build-time-checked configuration for embedded C, in C89
  with no parser in the binary. No cross-format tool was found.
- **Field 4.** Drift as an export from tools that already collect it
  (Ansible, osquery, Consul), not a collector of its own.
- **Field 2.** The git textconv as a feature of the diff, not a product.
- **Do not compete where the field is crowded.** Structural diff for
  YAML and policy for Kubernetes are served. Call dyff for display of
  YAML, conftest/OPA for policy, gitleaks for finding secrets, and sit
  beside Kconfig, Zephyr and Yocto instead of replacing them.

## To check before building

What remained unconfirmed after the reading of 2026-12-12 (G-10):

- AUTOSAR configuration tools: a class of products, with no one page.
- The latest release of each repository: activity is the latest push.
- Fields 2 and 4: whether a dedicated tool exists needs a new search.
