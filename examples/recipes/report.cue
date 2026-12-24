// The rules of report.rego as constraints on the report. CUE 0.14 and later
// (error).
//
//   cue vet -c -d '#Report' report.cue report.json
// start:1
package configforge

#Report: {
	configforge_report: 1
	profile:            string
	sources:            [...{name!: string, kind!: string, ...}]
	keys: "server.port": _
	keys: [string]: {
		definition: {sensitive: bool, ...}
		candidates: [...]
		selected:   {source: string, ...} | null
		...
	}

	// The kind of a source by the name a key's report gives it.
	let kinds = {for s in sources {(s.name): s.kind}}

	keys: {
		for key, entry in keys if entry.selected != null {
			let kind = kinds[entry.selected.source]
			if entry.definition.sensitive if kind == "file" || kind == "document" {
				(key): error("a secret set in a file")
			}
			if profile == "prod" if kind == "cli" {
				(key): error("set on the command line")
			}
			if profile == "prod" if key == "server.port" {
				for c in entry.candidates if c.present if c.source == entry.selected.source if c.value < 1024 {
					(key): error("needs root")
				}
			}
		}
	}
	...
}
// end:1
