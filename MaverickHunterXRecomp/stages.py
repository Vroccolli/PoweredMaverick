"""Short input and camera regression tests for the Normal route."""
import re
from replay import replay

def check(stage, end, buttons, distance):
    log = replay(stage, end, buttons, 30)
    positions = re.findall(rf"^Stage {stage} part 0 view (-?[0-9.]+) ", log, re.M)
    if not positions or min(map(float, positions)) > -distance:
        raise SystemExit(f'Stage {stage} did not reach camera distance {distance}')
    print(f'Stage {stage} reached camera distance {-min(map(float, positions))}')

if __name__ == '__main__':
    check(0,1510,'930-1510=20,985-1000=4000,1070-1080=8000,1325-1345=4000,1440-1450=8000',100)
    check(1,2050,'1390-2050=20,1510-1526=4000,1650-1660=8000,1770-1790=4000',200)
    check(2,1890,'1500-1890=20,1630-1648=4000,1590-1620=8000',60)
