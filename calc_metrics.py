"""
地铁线路布局质量指标计算脚本

使用方法:
    python calc_metrics.py --original exported_data/bvg.input_original.json --optimized exported_data/bvg.input_optimized.json
    python calc_metrics.py --dir exported_data  # 批量计算目录下所有数据集
"""

import json
import argparse
import math
import os
import csv
from collections import defaultdict
from typing import List, Tuple, Dict, Optional
import glob


def load_json(filepath: str) -> dict:
    """加载 JSON 文件"""
    with open(filepath, 'r', encoding='utf-8') as f:
        return json.load(f)


def build_graph(data: dict) -> Tuple[Dict[str, Tuple[float, float]], List[Tuple[str, str]], Dict[str, List[str]]]:
    """
    构建图结构
    返回: (节点坐标字典, 边列表, 邻接表)
    """
    # 节点坐标
    coords = {}
    for node in data['nodes']:
        node_id = node['id']
        x = node['metadata']['x']
        y = node['metadata']['y']
        coords[node_id] = (x, y)
    
    # 边列表
    edges = []
    for edge in data['edges']:
        edges.append((edge['source'], edge['target']))
    
    # 邻接表
    adj = defaultdict(list)
    for u, v in edges:
        adj[u].append(v)
        adj[v].append(u)
    
    return coords, edges, adj


def get_interchange_stations(adj: Dict[str, List[str]]) -> List[str]:
    """获取换乘站 (degree >= 3)"""
    return [node for node, neighbors in adj.items() if len(neighbors) >= 3]


def segment_intersection(p1: Tuple[float, float], p2: Tuple[float, float],
                         p3: Tuple[float, float], p4: Tuple[float, float],
                         eps: float = 1e-9) -> Optional[Tuple[float, float]]:
    """
    计算两线段的交点（不含端点）
    返回交点坐标，若无交点返回 None
    """
    d1 = (p2[0] - p1[0], p2[1] - p1[1])
    d2 = (p4[0] - p3[0], p4[1] - p3[1])
    
    cross = d1[0] * d2[1] - d1[1] * d2[0]
    
    if abs(cross) < 1e-10:
        return None  # 平行或共线
    
    t = ((p3[0] - p1[0]) * d2[1] - (p3[1] - p1[1]) * d2[0]) / cross
    s = ((p3[0] - p1[0]) * d1[1] - (p3[1] - p1[1]) * d1[0]) / cross
    
    if eps < t < 1 - eps and eps < s < 1 - eps:
        intersection = (p1[0] + t * d1[0], p1[1] + t * d1[1])
        return intersection
    
    return None


def calc_C_cross(coords: Dict[str, Tuple[float, float]], 
                 edges: List[Tuple[str, str]],
                 interchange_ids: List[str],
                 eps_node: float = 0.5) -> int:
    """
    计算几何交叉数 C_cross
    排除：相邻边交叉、换乘站位置的交叉
    """
    interchange_coords = [coords[i] for i in interchange_ids]
    
    cross_count = 0
    n_edges = len(edges)
    
    for i in range(n_edges - 1):
        for j in range(i + 1, n_edges):
            e1 = edges[i]
            e2 = edges[j]
            
            # 跳过相邻边（共享端点）
            if e1[0] in e2 or e1[1] in e2:
                continue
            
            p1 = coords[e1[0]]
            p2 = coords[e1[1]]
            p3 = coords[e2[0]]
            p4 = coords[e2[1]]
            
            intersection = segment_intersection(p1, p2, p3, p4)
            
            if intersection is not None:
                # 检查交点是否在换乘站位置
                is_at_interchange = False
                for ic in interchange_coords:
                    dist = math.sqrt((intersection[0] - ic[0])**2 + 
                                     (intersection[1] - ic[1])**2)
                    if dist <= eps_node:
                        is_at_interchange = True
                        break
                
                if not is_at_interchange:
                    cross_count += 1
    
    return cross_count


def calc_B(coords: Dict[str, Tuple[float, float]], 
           adj: Dict[str, List[str]]) -> int:
    """
    计算折弯代价 B
    对于 degree=2 的节点，计算转向角代价
    """
    B_total = 0
    
    for v, neighbors in adj.items():
        if len(neighbors) == 2:
            u1, u2 = neighbors[0], neighbors[1]
            
            # 计算两个方向角
            angle1 = math.atan2(coords[u1][1] - coords[v][1], 
                                coords[u1][0] - coords[v][0])
            angle2 = math.atan2(coords[u2][1] - coords[v][1], 
                                coords[u2][0] - coords[v][0])
            
            # 计算夹角
            diff = abs(angle1 - angle2)
            if diff > math.pi:
                diff = 2 * math.pi - diff
            
            # 折弯代价 = (180° - 夹角) / 45
            bend = (180 - diff * 180 / math.pi) / 45
            B_total += round(bend)
    
    return B_total


def calc_L(coords: Dict[str, Tuple[float, float]], 
           edges: List[Tuple[str, str]]) -> float:
    """计算总边长 L"""
    total = 0
    for u, v in edges:
        dx = coords[u][0] - coords[v][0]
        dy = coords[u][1] - coords[v][1]
        total += math.sqrt(dx**2 + dy**2)
    return total


def calc_CV(coords: Dict[str, Tuple[float, float]], 
            edges: List[Tuple[str, str]]) -> float:
    """计算边长变异系数 CV"""
    lengths = []
    for u, v in edges:
        dx = coords[u][0] - coords[v][0]
        dy = coords[u][1] - coords[v][1]
        lengths.append(math.sqrt(dx**2 + dy**2))
    
    mean_len = sum(lengths) / len(lengths)
    variance = sum((l - mean_len)**2 for l in lengths) / len(lengths)
    std_dev = math.sqrt(variance)
    
    return std_dev / mean_len if mean_len > 0 else 0


def calc_D(coords_orig: Dict[str, Tuple[float, float]], 
           coords_opt: Dict[str, Tuple[float, float]]) -> Dict[str, float]:
    """
    计算位移指标 D_sum, D_mean, D_max
    对比原始坐标和优化后坐标
    """
    displacements = []
    for node_id in coords_orig:
        if node_id in coords_opt:
            dx = coords_opt[node_id][0] - coords_orig[node_id][0]
            dy = coords_opt[node_id][1] - coords_orig[node_id][1]
            displacements.append(math.sqrt(dx**2 + dy**2))
    
    return {
        'D_sum': sum(displacements),
        'D_mean': sum(displacements) / len(displacements) if displacements else 0,
        'D_max': max(displacements) if displacements else 0
    }


def calc_R_order(coords_orig: Dict[str, Tuple[float, float]], 
                 coords_opt: Dict[str, Tuple[float, float]],
                 adj: Dict[str, List[str]],
                 eps_tie: float = 1.0) -> float:
    """
    计算出边顺序保持率 R_order
    对于 deg>=3 的节点，检查邻居的角度顺序是否保持（允许循环移位）
    """
    high_deg_nodes = [node for node, neighbors in adj.items() if len(neighbors) >= 3]
    
    if not high_deg_nodes:
        return 1.0
    
    pass_count = 0
    
    for v in high_deg_nodes:
        neighbors = adj[v]
        
        # 原始布局的角度排序
        angles_orig = []
        for u in neighbors:
            angle = math.atan2(coords_orig[u][1] - coords_orig[v][1],
                               coords_orig[u][0] - coords_orig[v][0])
            angles_orig.append((angle, u))
        angles_orig.sort()
        order_orig = [u for _, u in angles_orig]
        
        # 优化后布局的角度
        angles_opt = []
        for u in neighbors:
            angle = math.atan2(coords_opt[u][1] - coords_opt[v][1],
                               coords_opt[u][0] - coords_opt[v][0])
            angles_opt.append((angle, u))
        
        # Tie 检测
        angles_deg = [a * 180 / math.pi for a, _ in angles_opt]
        has_tie = False
        for i in range(len(angles_deg) - 1):
            for j in range(i + 1, len(angles_deg)):
                diff = abs(angles_deg[i] - angles_deg[j])
                if diff > 180:
                    diff = 360 - diff
                if diff <= eps_tie:
                    has_tie = True
                    break
            if has_tie:
                break
        
        if has_tie:
            continue  # fail
        
        # 检查循环移位
        angles_opt.sort()
        order_opt = [u for _, u in angles_opt]
        
        is_cyclic_match = False
        n = len(order_orig)
        for shift in range(n):
            shifted = order_orig[shift:] + order_orig[:shift]
            if shifted == order_opt:
                is_cyclic_match = True
                break
        
        if is_cyclic_match:
            pass_count += 1
    
    return pass_count / len(high_deg_nodes)


def calc_L_overlap(coords: Dict[str, Tuple[float, float]], 
                   edges: List[Tuple[str, str]],
                   angle_tol: float = 5.0,
                   dist_tol: float = 0.5) -> float:
    """
    计算重叠段总长度 L_overlap
    检测非相邻边的共线重叠
    """
    n_edges = len(edges)
    if n_edges < 2:
        return 0
    
    total_overlap = 0
    
    for i in range(n_edges - 1):
        for j in range(i + 1, n_edges):
            e1 = edges[i]
            e2 = edges[j]
            
            # 跳过相邻边
            if e1[0] in e2 or e1[1] in e2:
                continue
            
            p1 = coords[e1[0]]
            p2 = coords[e1[1]]
            p3 = coords[e2[0]]
            p4 = coords[e2[1]]
            
            # 检查方向角是否接近
            angle1 = math.atan2(p2[1] - p1[1], p2[0] - p1[0]) * 180 / math.pi
            angle2 = math.atan2(p4[1] - p3[1], p4[0] - p3[0]) * 180 / math.pi
            
            angle_diff = abs(angle1 - angle2)
            if angle_diff > 180:
                angle_diff = 360 - angle_diff
            if angle_diff > 90:
                angle_diff = 180 - angle_diff
            
            if angle_diff > angle_tol:
                continue
            
            # 检查距离（点到直线的距离）
            line_len = math.sqrt((p2[0] - p1[0])**2 + (p2[1] - p1[1])**2)
            if line_len < 1e-10:
                continue
            
            dist = abs((p2[1] - p1[1]) * p3[0] - (p2[0] - p1[0]) * p3[1] + 
                       p2[0] * p1[1] - p2[1] * p1[0]) / line_len
            
            if dist > dist_tol:
                continue
            
            # 计算重叠长度
            dir_x = (p2[0] - p1[0]) / line_len
            dir_y = (p2[1] - p1[1]) / line_len
            
            t1 = 0
            t2 = line_len
            t3 = (p3[0] - p1[0]) * dir_x + (p3[1] - p1[1]) * dir_y
            t4 = (p4[0] - p1[0]) * dir_x + (p4[1] - p1[1]) * dir_y
            
            seg1 = (min(t1, t2), max(t1, t2))
            seg2 = (min(t3, t4), max(t3, t4))
            
            overlap_start = max(seg1[0], seg2[0])
            overlap_end = min(seg1[1], seg2[1])
            
            if overlap_end > overlap_start:
                total_overlap += (overlap_end - overlap_start)
    
    return total_overlap


def calculate_all_metrics(original_file: str, optimized_file: str) -> dict:
    """
    计算所有指标
    
    Args:
        original_file: 原始布局 JSON 文件路径
        optimized_file: 优化后布局 JSON 文件路径
    
    Returns:
        包含所有指标的字典
    """
    # 加载数据
    data_orig = load_json(original_file)
    data_opt = load_json(optimized_file)
    
    # 构建图
    coords_orig, edges, adj = build_graph(data_orig)
    coords_opt, _, _ = build_graph(data_opt)
    
    # 获取换乘站
    interchange_ids = get_interchange_stations(adj)
    
    # 计算所有指标
    n_nodes = len(coords_orig)
    n_edges = len(edges)
    n_interchanges = len(interchange_ids)
    
    C_cross = calc_C_cross(coords_opt, edges, interchange_ids)
    B = calc_B(coords_opt, adj)
    L = calc_L(coords_opt, edges)
    CV = calc_CV(coords_opt, edges)
    D = calc_D(coords_orig, coords_opt)
    R_order = calc_R_order(coords_orig, coords_opt, adj)
    L_overlap = calc_L_overlap(coords_opt, edges)
    
    return {
        'n_nodes': n_nodes,
        'n_edges': n_edges,
        'n_interchanges': n_interchanges,
        'C_cross': C_cross,
        'B': B,
        'L': round(L, 2),
        'CV': round(CV, 4),
        'D_sum': round(D['D_sum'], 2),
        'D_mean': round(D['D_mean'], 4),
        'D_max': round(D['D_max'], 4),
        'R_order': round(R_order, 4),
        'L_overlap': round(L_overlap, 4)
    }


def process_directory(dir_path: str, output_csv: str = None):
    """
    批量处理目录下的所有数据集
    
    Args:
        dir_path: 包含 JSON 文件的目录
        output_csv: 输出 CSV 文件路径
    """
    # 查找所有 *_original.json 文件
    original_files = glob.glob(os.path.join(dir_path, "*_original.json"))
    
    results = []
    
    for orig_file in sorted(original_files):
        # 推断优化后文件路径
        opt_file = orig_file.replace("_original.json", "_optimized.json")
        
        if not os.path.exists(opt_file):
            print(f"Warning: Optimized file not found: {opt_file}")
            continue
        
        # 提取数据集名称
        dataset = os.path.basename(orig_file).replace("_original.json", "")
        
        print(f"Processing: {dataset}")
        
        metrics = calculate_all_metrics(orig_file, opt_file)
        metrics['dataset'] = dataset
        results.append(metrics)
        
        # 打印结果
        print(f"  C_cross: {metrics['C_cross']}, B: {metrics['B']}, L: {metrics['L']}")
        print(f"  CV: {metrics['CV']}, D_mean: {metrics['D_mean']}, D_max: {metrics['D_max']}")
        print(f"  R_order: {metrics['R_order']}, L_overlap: {metrics['L_overlap']}")
        print()
    
    # 输出汇总表
    if results:
        print("\n" + "=" * 80)
        print("Summary:")
        print("=" * 80)
        
        # 打印表头
        headers = ['dataset', 'n_nodes', 'n_edges', 'n_interchanges', 
                   'C_cross', 'B', 'L', 'CV', 'D_sum', 'D_mean', 'D_max', 
                   'R_order', 'L_overlap']
        print(",".join(headers))
        
        for r in results:
            values = [str(r.get(h, '')) for h in headers]
            print(",".join(values))
        
        # 保存到 CSV
        if output_csv:
            with open(output_csv, 'w', newline='', encoding='utf-8') as f:
                writer = csv.DictWriter(f, fieldnames=headers)
                writer.writeheader()
                writer.writerows(results)
            print(f"\nResults saved to: {output_csv}")
    
    return results


def main():
    parser = argparse.ArgumentParser(description='计算地铁线路布局质量指标')
    parser.add_argument('--original', '-o', type=str, help='原始布局 JSON 文件')
    parser.add_argument('--optimized', '-p', type=str, help='优化后布局 JSON 文件')
    parser.add_argument('--dir', '-d', type=str, help='批量处理目录')
    parser.add_argument('--output', type=str, default='.csv', 
                        help='输出 CSV 文件路径')
    
    args = parser.parse_args()
    
    if args.dir:
        # 批量处理模式
        process_directory(args.dir, args.output)
    elif args.original and args.optimized:
        # 单文件处理模式
        metrics = calculate_all_metrics(args.original, args.optimized)
        print("Metrics:")
        for key, value in metrics.items():
            print(f"  {key}: {value}")
    else:
        parser.print_help()
        print("\nExamples:")
        print("  python calc_metrics.py --original exported_data/bvg.input_original.json --optimized exported_data/bvg.input_optimized.json")
        print("  python calc_metrics.py --dir exported_data --output results.csv")


if __name__ == "__main__":
    main()