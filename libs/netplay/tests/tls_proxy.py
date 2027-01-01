"""Takes encrypted connections on PORT and passes them on, decrypted, to PORT + 1.
Prints the version of TLS of each."""
import asyncio, ssl, sys

port = int(sys.argv[1])
context = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
context.load_cert_chain(sys.argv[2], sys.argv[3])


async def copy(reader, writer):
    try:
        while data := await reader.read(65536):
            writer.write(data)
            await writer.drain()
    except OSError:
        pass
    finally:
        writer.close()


async def serve(reader, writer):
    print(writer.get_extra_info("ssl_object").version(), flush=True)
    out_reader, out_writer = await asyncio.open_connection("127.0.0.1", port + 1)
    await asyncio.gather(copy(reader, out_writer), copy(out_reader, writer))


async def main():
    server = await asyncio.start_server(serve, "127.0.0.1", port, ssl=context)
    await server.serve_forever()

asyncio.run(main())
