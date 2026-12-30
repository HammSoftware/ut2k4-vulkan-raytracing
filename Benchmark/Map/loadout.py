"""Stock UT2004 supplies on the two raised side aisles of each chamber."""

# Entries are weapon class, matching ammunition pickup and its height above
# the deck. The Assault box supplies both bullets and grenades in UT2004.
# Weapons without a separate ammo pickup recharge, use infinite ammo or
# respawn on their own base (the three single-shot weapons in RANGE).
HALLS=(
    (-2048, 1, (
        ('XWeapons.AssaultRifle','AssaultAmmoPickup',13),
        ('XWeapons.BioRifle','BioAmmoPickup',9),
        ('XWeapons.ShieldGun',None,0)), 'NewHealthCharger'),
    (0, 1, (
        ('XWeapons.LinkGun','LinkAmmoPickup',11),
        ('XWeapons.ShockRifle','ShockAmmoPickup',32),
        ('XWeapons.Translauncher',None,0)), 'ShieldCharger'),
    (2048, 1, (
        ('XWeapons.RocketLauncher','RocketAmmoPickup',14),
        ('XWeapons.FlakCannon','FlakAmmoPickup',9),
        ('Onslaught.ONSGrenadeLauncher','ONSGrenadeAmmoPickup',15)), 'UDamageCharger'),
    (2048,-1, (
        ('XWeapons.Redeemer',None,0),
        ('OnslaughtFull.ONSPainter',None,0),
        ('XWeapons.Painter',None,0)), 'NewSuperHealthCharger'),
    (0,-1, (
        ('XWeapons.Minigun','MinigunAmmoPickup',13),
        ('Onslaught.ONSMineLayer','ONSMineAmmoPickup',19),
        ('Onslaught.ONSAVRiL','ONSAVRiLAmmoPickup',20)), 'SuperShieldCharger'),
    (-2048,-1, (
        ('XWeapons.SniperRifle','SniperAmmoPickup',19),
        ('UTClassic.ClassicSniperRifle','ClassicSniperAmmoPickup',16),
        ('XWeapons.SuperShockRifle',None,0)), 'AdrenalinePickup'),
)

def supplies():
    # Keep the central camera path, spawn points and sightlines clear.
    deck=8
    for hall,(cx,side,weapons,power) in enumerate(HALLS,1):
        for i,(weapon,ammo,height) in enumerate(weapons):
            x=cx+704 if i==1 else cx-704
            d=804 if i==2 else 500
            if hall==4:
                # xWeaponBase forces a delayed spawn for inventory group 0.
                # Use the stock power-up base with an explicit weapon pickup
                # so the first shot is available at the start of the match.
                yield 'UDamageCharger',(x,side*d,deck+6),dict(PowerUp=f"Class'{weapon}Pickup'",bDelayedSpawn=False)
            else:
                yield 'NewWeaponBase',(x,side*d,deck+4),dict(WeaponType=f"Class'{weapon}'")
            if ammo:
                yield ammo,(x,side*(d+136),deck+height),{}
        if power=='AdrenalinePickup':
            yield power,(cx+704,side*804,deck+24),{}
        else:
            yield power,(cx+704,side*804,deck+6),dict(bDelayedSpawn=False)
        if not weapons[2][1]:
            yield 'MiniHealthPack',(cx-704,side*940,deck+27),{}
        yield 'AdrenalinePickup',(cx+704,side*940,deck+24),{}
