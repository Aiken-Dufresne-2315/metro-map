import json
from collections import defaultdict

with open('output/preprocessed.json') as f:
    data = json.load(f)

sections = data['sections']
print(f'Total sections: {len(sections)}')

# Group sections by their endpoints
edge_sections = defaultdict(list)
for sec in sections:
    key = tuple(sorted([sec['sourceID'], sec['targetID']]))
    edge_sections[key].append(sec)

# Find edges with multiple sections (shared by multiple lines)
multi = {k: v for k, v in edge_sections.items() if len(v) > 1}
print(f'\nEdges with multiple sections (same endpoints): {len(multi)}')
for k, v in multi.items():
    src_label = k[0][-6:]
    tgt_label = k[1][-6:]
    ids = [s['id'] for s in v]
    print(f'  {src_label} -- {tgt_label}: {ids}')

# Check lineID field
print('\n--- Sample sections ---')
for sec in sections[:5]:
    print(f"  id={sec['id']}, lineID={sec.get('lineID','?')}, src={sec['sourceID'][-6:]}, tgt={sec['targetID'][-6:]}")

# U1 and U3 analysis
u1_secs = [s for s in sections if s['id'].startswith('U1_')]
u3_secs = [s for s in sections if s['id'].startswith('U3_')]
print(f'\nU1 sections: {len(u1_secs)}')
print(f'U3 sections: {len(u3_secs)}')

# Check if same-endpoint sections exist for U1/U3
u1_edges = set()
for s in u1_secs:
    key = tuple(sorted([s['sourceID'], s['targetID']]))
    u1_edges.add(key)
u3_edges = set()
for s in u3_secs:
    key = tuple(sorted([s['sourceID'], s['targetID']]))
    u3_edges.add(key)
overlap = u1_edges & u3_edges
print(f'Same-endpoint edges in both U1 and U3: {len(overlap)}')
for k in overlap:
    print(f'  {k[0][-6:]} -- {k[1][-6:]}')

# Now check the actual direction overlap problem in optimized output
print('\n\n=== DIRECTION OVERLAP ANALYSIS ===')
with open('output/octilinear_optimized.json') as f:
    opt = json.load(f)

opt_nodes = {n['id']: (n['metadata']['x'], n['metadata']['y']) for n in opt['nodes']}
import math

def get_angle(dx, dy):
    a = math.atan2(dy, dx) * 180 / math.pi
    return a if a >= 0 else a + 360

def snap_to_octilinear(angle):
    dirs = [0, 45, 90, 135, 180, 225, 270, 315]
    best = min(dirs, key=lambda d: min(abs(angle-d), 360-abs(angle-d)))
    return best

# Build adjacency: node -> list of (section_id, outgoing_direction)
adj = defaultdict(list)
for sec in opt['sections']:
    src, tgt = sec['sourceID'], sec['targetID']
    x1, y1 = opt_nodes[src]
    x2, y2 = opt_nodes[tgt]
    angle_from_src = get_angle(x2-x1, y2-y1)
    angle_from_tgt = get_angle(x1-x2, y1-y2)
    dir_from_src = snap_to_octilinear(angle_from_src)
    dir_from_tgt = snap_to_octilinear(angle_from_tgt)
    adj[src].append((sec['id'], dir_from_src))
    adj[tgt].append((sec['id'], dir_from_tgt))

# Find nodes with overlapping directions
print(f'\nNodes with same-direction edges:')
overlap_count = 0
for node_id, edges in adj.items():
    if len(edges) < 2:
        continue
    # Group by direction
    dir_groups = defaultdict(list)
    for sec_id, direction in edges:
        dir_groups[direction].append(sec_id)
    
    for direction, sec_ids in dir_groups.items():
        if len(sec_ids) > 1:
            # Check if these are same-endpoint sections (shared lines)
            same_edge_groups = defaultdict(list)
            for sid in sec_ids:
                sec = next(s for s in opt['sections'] if s['id'] == sid)
                key = tuple(sorted([sec['sourceID'], sec['targetID']]))
                same_edge_groups[key].append(sid)
            
            # Report: group by whether they share endpoints
            for edge_key, group_ids in same_edge_groups.items():
                pass  # same endpoints = expected overlap
            
            # Find pairs that DON'T share endpoints
            all_keys = list(same_edge_groups.keys())
            for i in range(len(all_keys)):
                for j in range(i+1, len(all_keys)):
                    # These are different edges going in same direction from same node
                    secs_i = same_edge_groups[all_keys[i]]
                    secs_j = same_edge_groups[all_keys[j]]
                    node_label = next(n['label'] for n in opt['nodes'] if n['id'] == node_id)
                    print(f'  {node_label} ({node_id[-6:]}): dir={direction}deg')
                    print(f'    Group 1: {secs_i}')
                    print(f'    Group 2: {secs_j}')
                    overlap_count += 1
            
            # Also report same-endpoint overlaps
            for edge_key, group_ids in same_edge_groups.items():
                if len(group_ids) > 1:
                    pass  # This is expected (shared lines)

print(f'\nTotal real direction overlaps (different edges, same direction): {overlap_count}')
