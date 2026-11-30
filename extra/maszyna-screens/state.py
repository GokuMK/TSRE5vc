"""The dictionary MaSzyna gives a Python screen on each refresh, with neutral values.

Built after TTrain::GetTrainState (vehicle/Train.cpp) and TTrainParameters::serialize (world/mtable.cpp) of
MaSzyna's source: the same keys, each with the Python type its C++ value becomes (bool, int, float, str).
A scenario sets the values that matter; the rest stay neutral (off, zero, empty).
"""

UNITS = 8  # the induction-motor and diesel tables: units 1..8
CARS = 20  # the per-car tables: cars 1..20
INVERTERS = 4  # inverters a unit, eimp_c<unit>_inv<n>_*: as many as the scenario says (invno), 4 here
STATION_FIELDS = {'name': '', 'fclt': '', 'lctn': 0.0, 'vmax': -1.0, 'ah': -1, 'am': -1.0, 'dh': -1, 'dm': -1.0,
                  'tracks': 1}


def neutral():
    """Every key of GetTrainState, off and zero, no timetable."""
    s = {
        'name': '', 'cab': 1, 'cabactive': 0, 'master': False,
        'battery': False, 'linebreaker': False, 'main_init': False, 'main_ready': False, 'converter': False,
        'converter_overload': False, 'compress': False, 'pant_compressor': False, 'lights_front': 0,
        'lights_rear': 0, 'off_from_dimmer': False, 'lights_compartments': False, 'lights_train_front': 0,
        'lights_train_rear': 0,
        'direction': 0, 'mainctrl_pos': 0, 'mainctrl_pos_count': 0, 'main_ctrl_actual_pos': 0, 'scndctrl_pos': 0,
        'dynamicbrake_pos': 0, 'scnd_ctrl_actual_pos': 0, 'brakectrl_pos': 0.0, 'localbrake_pos': 0.0,
        'new_speed': 0.0, 'speedctrl': 0.0, 'speedctrlpower': 0.0, 'speedctrlactive': False,
        'speedctrlstandby': False,
        'manual_brake': False, 'dir_brake': False, 'indir_brake': False, 'emergency_brake': False,
        'brake_delay_flag': 0, 'brake_op_mode_flag': 0, 'pipelock': False,
        'ca': False, 'shp': False, 'distance_counter': 0.0, 'pantpress': 0.0,
        'radio': False, 'radio_fuse': False, 'radio_channel': 1, 'radio_volume': 1.0, 'door_lock': False,
        'door_step': False, 'door_permit_left': False, 'door_permit_right': False,
        'velocity': 0.0, 'tractionforce': 0.0, 'slipping_wheels': False, 'sanding': False, 'odometer': 0.0,
        'odometer_total': 0.0,
        'traction_voltage': 0.0, 'voltage': 0.0, 'im': 0.0, 'fuse': False, 'epfuse': False, 'power_drawn': 0.0,
        'power_returned': 0.0,
        'compressors_no': 0, 'car_no': 1, 'power_no': 0, 'unit_no': 1,
        'velocity_desired': 0.0, 'velroad': 0.0, 'vellimitlast': 0.0, 'velsignallast': 0.0, 'velsignalnext': 0.0,
        'velnext': 0.0, 'actualproximitydist': 0.0,
        'train_atpassengerstop': False, 'train_length': 0.0,
        'scenario': 'harness.scn', 'hours': 12, 'minutes': 0, 'seconds': 0, 'air_temperature': 15.0,
        'light_level': 1.0,
    }
    for i in range(30):
        s['universal%d' % i] = False
    for k in ('fd', 'fdt', 'fdb', 'pd', 'pdt', 'pdb', 'itothv', '1', '2', '3'):
        s['eimp_t_' + k] = 0.0
    for u in range(1, UNITS + 1):
        for k in ('fr', 'frt', 'frb', 'pr', 'prt', 'prb', 'im', 'vm', 'ihv', 'uhv'):
            s['eimp_c%d_%s' % (u, k)] = 0.0
        for k in ('enrot', 'nrot', 'fill_des', 'fill_real', 'clutch_des', 'clutch_real', 'water_temp', 'oil_press',
                  'engine_temp', 'retarder_fill'):
            s['diesel_param_%d_%s' % (u, k)] = 0.0
        for k in ('ms', 'fuse', 'batt', 'conv', 'heat'):
            s['eimp_c%d_%s' % (u, k)] = False
        s['eimp_c%d_cv' % u] = 0.0
        for k in ('pf', 'pr', 'comp_a', 'comp_w'):
            s['eimp_u%d_%s' % (u, k)] = False
        s['eimp_c%d_invno' % u] = 0
        for n in range(1, INVERTERS + 1):
            for k in ('act', 'error', 'allow'):
                s['eimp_c%d_inv%d_%s' % (u, n, k)] = False
    for c in range(1, CARS + 1):
        for k in ('bc', 'bp', 'sp', 'cp', 'rp', 'mass', 'spring'):
            s['eimp_pn%d_%s' % (c, k)] = 0.0
        for k in ('spring_active', 'spring_shutoff'):
            s['brakes_%d_%s' % (c, k)] = False
        for k in ('doors_', 'doors_l_', 'doors_r_', 'doorstep_l_', 'doorstep_r_', 'slip_'):
            s['%s%d' % (k, c)] = False
        s['doors_no_%d' % c] = 0
        s['code_%d' % c] = '0'
        s['car_name%d' % c] = ''
    s.update(timetable(None))
    return s


def timetable(t):
    """The timetable's keys (TTrainParameters::serialize). None: no timetable ("none", no stations).

    t: {"number", "category", "name", "from", "to", "index", "start", "braking", "engine", "load",
        "stations": [{"name", "fclt", "km", "vmax", "arrive": "hh:mm" or null, "depart": "hh:mm" or null,
                      "tracks"}]}
    """
    t = t or {}
    stations = t.get('stations', [])
    s = {
        'trainnumber': t.get('number', 'none'), 'traincategory': t.get('category', ''),
        'trainname': t.get('name', ''), 'train_brakingmassratio': float(t.get('braking', 0.0)),
        'train_enginetype': t.get('engine', ''), 'train_engineload': float(t.get('load', 0.0)),
        'train_stationfrom': t.get('from', stations[0]['name'] if stations else ''),
        'train_stationto': t.get('to', stations[-1]['name'] if stations else ''),
        'train_stationindex': int(t.get('index', 1 if stations else 0)), 'train_stationcount': len(stations),
        'train_stationstart': int(t.get('start', 1 if stations else 0)),
    }
    for i, st in enumerate(stations, 1):
        p = 'train_station%d_' % i
        s[p + 'name'] = st.get('name', '')
        s[p + 'fclt'] = st.get('fclt', '')
        s[p + 'lctn'] = float(st.get('km', 0.0))
        s[p + 'vmax'] = float(st.get('vmax', -1.0))
        for key, hour, minute in (('arrive', 'ah', 'am'), ('depart', 'dh', 'dm')):
            when = st.get(key)
            if when:
                h, m = when.split(':')
                s[p + hour], s[p + minute] = int(h), float(m)
            else:
                s[p + hour], s[p + minute] = -1, -1.0
        s[p + 'tracks'] = int(st.get('tracks', 1))
    return s
