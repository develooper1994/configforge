# Only forward the two explicitly non-sensitive inputs used by this policy.
if .predicted != true or .mode != "blind" then
  error("expected a value-blind predicted report")
else
  {keys: (.keys | with_entries(
    select((.key == "pool.min" or .key == "pool.max") and
           .value.definition.sensitive == false)
    | .value |= {
        selected: {source: .selected.source},
        candidates: (.candidates | map({
          source, present, value, _loc: .at
        }))
      }
  ))}
end
