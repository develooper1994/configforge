package main

# A missing or ambiguous selected value cannot satisfy this policy.
winner(key) := matches[0] if {
    entry := input.keys[key]
    matches := [candidate |
        some candidate in entry.candidates
        candidate.source == entry.selected.source
        candidate.present == true
        is_number(candidate.value)
    ]
    count(matches) == 1
}

deny contains msg if {
    some key in ["pool.min", "pool.max"]
    not winner(key)
    msg := sprintf("%s has no unambiguous selected number", [key])
}

deny contains msg if {
    minimum := winner("pool.min")
    maximum := winner("pool.max")
    maximum.value < minimum.value
    loc := object.get(maximum, "_loc", null)
    msg := sprintf("%v: pool.max must be at least pool.min", [loc])
}
