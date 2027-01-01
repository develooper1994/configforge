SELECT name, port FROM s
WHERE (port BETWEEN 80 AND 9007199254740993 AND NOT (name IN ('db', 'nobody') OR load >= 9))
   OR port IS NULL
   OR 8080.5 < port AND tls <> 0 AND name > 'a'
