"""Select the Chinese production/copyright image in the localized TM credits."""

import argparse
from pathlib import Path
from xml.etree import ElementTree


IMAGE = 'スタッフロール_ロゴ_制作age_著作aNCHOR_白'
LOCALIZED_IMAGE = IMAGE + '_ck'


def route_credits(raw):
    old = f'<image name="{IMAGE}" />'.encode()
    new = f'<image name="{LOCALIZED_IMAGE}" />'.encode()
    if raw.count(old) != 1 or new in raw:
        raise ValueError('Expected one unmodified localized credits binding')
    source = ElementTree.fromstring(raw)
    result = raw.replace(old, new)
    routed = ElementTree.fromstring(result)
    slots = [item for item in routed.findall('./images/image') if item.get('name') == LOCALIZED_IMAGE]
    if len(slots) != 1:
        raise ValueError('Localized credits binding is missing')
    slots[0].set('name', IMAGE)
    if ElementTree.tostring(source) != ElementTree.tostring(routed):
        raise ValueError('Other credits bindings changed')
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='TM Chinese staff-roll XML before the image binding change')
    parser.add_argument('output', type=Path, help='New localized XML')
    args = parser.parse_args()
    body = route_credits(args.source.read_bytes())
    with args.output.open('xb') as output:
        output.write(body)


if __name__ == '__main__':
    main()
