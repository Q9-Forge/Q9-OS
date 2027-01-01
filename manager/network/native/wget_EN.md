# wget

Downloads a file from a web server.

## Usage

```text
wget [-O file] URL
```

## Options

| Option | Description |
| --- | --- |
| `-O file` | Name of the new file. |
| `-?` | Displays the syntax. |

## Description

`wget` saves the file under the last part of the address, otherwise as `index.html`. It does not overwrite an existing file. It supports `http://`, but not yet `https://`.

## Examples

```text
wget http://192.168.1.20:8000/notes.txt
wget -O /dd/page http://example.com/
```

## See also

`scp`, `tftp`
