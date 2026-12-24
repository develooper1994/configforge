# What a production configuration may not do, judged on a report
# (examples/c/recipe_report.c writes one). Rego v1, OPA 1.0 and later.
#
#   opa eval --format raw --input report.json --data report.rego data.configforge.deny
# start:1
package configforge

# A source by the name a key's report gives it.
kind(name) := k if {
	some s in input.sources
	s.name == name
	k := s.kind
}

# The candidate that won, of a key that has a value.
winner(entry) := c if {
	some c in entry.candidates
	c.present
	c.source == entry.selected.source
}

deny contains msg if {
	some key, entry in input.keys
	entry.definition.sensitive
	kind(entry.selected.source) in {"file", "document"}
	msg := sprintf("%s: a secret set in a file, at %s", [key, winner(entry).at])
}

deny contains msg if {
	input.profile == "prod"
	port := winner(input.keys["server.port"]).value
	port < 1024
	msg := sprintf("server.port: %d needs root", [port])
}

deny contains msg if {
	input.profile == "prod"
	some key, entry in input.keys
	kind(entry.selected.source) == "cli"
	msg := sprintf("%s: set on the command line, at %s", [key, winner(entry).at])
}

# A report this policy cannot read is not a report it allows.
deny contains "not a configuration report of schema 1" if {
	object.get(input, "configforge_report", null) != 1
}

deny contains "server.port: no value to judge" if {
	not winner(input.keys["server.port"]).value
}
# end:1
