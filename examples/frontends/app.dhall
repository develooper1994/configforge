-- Export: dhall-to-json --file app.dhall
let domain = "example.com"

in  { server.port = 8080
    , log.level = "info"
    , db.host = "db.${domain}"
    }
