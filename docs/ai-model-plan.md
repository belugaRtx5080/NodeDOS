# NodeDOS AI model plan

Decided with the user on 2026-12-30.

## Model

- Byte-level tiny transformer, about 500k parameters, all weights inside
  the kernel (int8, roughly 500 KB).
- Indicative shape: 4 layers, d_model 96, context 128, 505536 parameters, vocab 256 bytes.
- Inference in freestanding C inside the kernel, exposed as `ai <text>`.
- Training on the Muse VM (4 vCPU AMD EPYC, no GPU) with a C trainer;
  weights exported to a generated header.

## Dataset (target about 20M tokens)

- Linux documentation and man pages.
- README/docs of popular GitHub projects with permissive licenses only.
- Mathematics and algebra problems with worked solutions.
- English learning material and TinyStories-style text so it can talk.
- NodeDOS docs, help text and journal lines, repeated for style.
- Python augmentation: typos, letter swaps and dropped letters on
  10-15% of the text so the model understands misspelled user input
  without learning to write with errors itself.

## Notes

- 2M parameters was considered; weights would need a separate lazily
  loaded module. The user chose 500k in-kernel for the first version.
- Training is an overnight job; checkpoints and loss curves go to the
  journal so progress is visible from the phone.
