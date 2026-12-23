// Export: jsonnet app.jsonnet
local domain = 'example.com';

{
  server: { port: 8080 },
  log: { level: 'info' },
  db: { host: 'db.' + domain },
}
