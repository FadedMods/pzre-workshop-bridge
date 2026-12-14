-- Intentionally invalid. Run only after LootPriorEdit, in the rejection profile.
-- An uneven items array must fail even if another pool in this edit is valid.
ProceduralDistributions = {list = {
    BridgeValidSibling = {rolls=1, items={"Base.Hammer", 1}},
    BridgeInvalidSibling = {rolls=1, items={"Base.Hammer"}}
}}
