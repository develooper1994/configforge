// Export: cue export app.cue
package app

// A constraint and a value meet by CUE's unification.
server: port: int & >0 & <65536
server: port: 8080

log: level: "info" | "debug" | "warn"
log: level: "info"

db: host: "db.example.com"
