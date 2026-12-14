-- Insert before the map and armory scripts in the disposable two-mod profile.
BridgePriorLoot = {
    root = ProceduralDistributions,
    list = ProceduralDistributions.list,
    garage = ProceduralDistributions.list.GarageTools.items,
    suburbs = SuburbsDistributions,
    direct = SuburbsDistributions.bar.sidetable,
}
table.insert(BridgePriorLoot.garage, "Base.Hammer")
table.insert(BridgePriorLoot.garage, 0.125)
