"""Print every DLL a PE file imports (normal + delay-load). Usage: python3 imports.py <exe>"""
import sys
import pefile

pe = pefile.PE(sys.argv[1], fast_load=True)
pe.parse_data_directories(directories=[
    pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"],
    pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"],
])
for e in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
    print("import", e.dll.decode(), len(e.imports))
for e in getattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT", []):
    print("delay ", e.dll.decode(), len(e.imports))
