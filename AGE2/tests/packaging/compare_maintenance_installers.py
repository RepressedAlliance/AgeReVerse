"""Compare the raw embedded payload and the PE outside CSC's volatile fields."""

import argparse
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from struct import unpack_from
from zipfile import ZipFile
import json

import pefile


def payload(raw):
    with ZipFile(BytesIO(raw)) as embedded:
        start = embedded.infolist()[0].header_offset
        size, = unpack_from('<I', raw, start - 4)
        if raw[start:start + 4] != b'PK\x03\x04' or not embedded.start_dir < start + size <= len(raw):
            raise ValueError('Invalid embedded payload range')
        return raw[start:start + size], len(embedded.infolist())


def compiler_fields(raw):
    pe = pefile.PE(data=raw, fast_load=True)
    timestamp = pe.FILE_HEADER.get_field_absolute_offset('TimeDateStamp')
    clr = pe.OPTIONAL_HEADER.DATA_DIRECTORY[14].VirtualAddress
    metadata_rva, = unpack_from('<I', raw, pe.get_offset_from_rva(clr) + 8)
    base = pe.get_offset_from_rva(metadata_rva)
    length, = unpack_from('<I', raw, base + 12)
    stream = base + 20 + length
    count, = unpack_from('<H', raw, stream - 2)
    for _ in range(count):
        relative, size = unpack_from('<II', raw, stream)
        end = raw.index(b'\0', stream + 8)
        if raw[stream + 8:end] == b'#GUID':
            if size != 16:
                raise ValueError('This compiler layout does not have a single module GUID')
            return {'COFF TimeDateStamp': (timestamp, 4), 'CLR MVID': (base + relative, size)}
        stream = (end + 4) & ~3
    raise ValueError('No CLR module identifier found')


def compare(sealed, rebuilt):
    old_payload, members = payload(sealed)
    new_payload, new_members = payload(rebuilt)
    if old_payload != new_payload or members != new_members:
        raise ValueError('Embedded payload bytes differ')
    fields = compiler_fields(sealed)
    normalized = bytearray(rebuilt)
    if fields != compiler_fields(rebuilt):
        raise ValueError('Compiler field locations differ')
    for start, length in fields.values():
        normalized[start:start + length] = sealed[start:start + length]
    if normalized != sealed:
        raise ValueError('The PE differs outside the timestamp and MVID')
    return {'sealed_sha256': sha256(sealed).hexdigest(), 'rebuilt_sha256': sha256(rebuilt).hexdigest(),
            'payload_sha256': sha256(old_payload).hexdigest(), 'payload_members': members,
            'normalized_fields': fields}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--published-zip', type=Path, required=True)
    parser.add_argument('--rebuilt', type=Path, required=True)
    args = parser.parse_args()
    with ZipFile(args.published_zip) as archive:
        print(json.dumps(compare(archive.read(args.rebuilt.name), args.rebuilt.read_bytes()), indent=2))


if __name__ == '__main__':
    main()
