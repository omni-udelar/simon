#!/usr/bin/env python3
import os
import sys
import numpy as np
import pandas as pd

def main():
    if len(sys.argv) < 2:
        print("Usage: python check_npy.py <directory>")
        sys.exit(1)

    dir_path = sys.argv[1]
    
    print(f"Checking dataset in {dir_path}...\n")
    
    csv_path = os.path.join(dir_path, 'requests_and_globals.csv')
    if os.path.exists(csv_path):
        df = pd.read_csv(csv_path)
        print(f"--- requests_and_globals.csv ---")
        print(f"Shape: {df.shape}")
        print("Columns:")
        print(df.columns.tolist())
        print("Head (2 rows):")
        print(df.head(2))
        print("\n")
    else:
        print(f"Warning: {csv_path} not found.")

    npy_files = ['link_gsnr.npy', 'link_ase.npy', 'link_nli.npy', 'link_occ.npy']
    for file in npy_files:
        path = os.path.join(dir_path, file)
        if os.path.exists(path):
            arr = np.load(path)
            print(f"--- {file} ---")
            print(f"Shape: {arr.shape}")
            print(f"Dtype: {arr.dtype}")
            if arr.size > 0:
                print(f"Sample data [0, :3]: {arr[0, :3]}")
            print("\n")
        else:
            print(f"Warning: {path} not found.")

if __name__ == '__main__':
    main()
